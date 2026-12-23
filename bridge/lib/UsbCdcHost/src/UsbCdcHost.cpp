// UsbCdcHost.cpp: see UsbCdcHost.h

#include "UsbCdcHost.h"

namespace {
constexpr uint8_t REQUEST_SET_LINE_CODING = 0x20;
constexpr uint8_t REQUEST_SET_CONTROL_LINE_STATE = 0x22;
constexpr uint16_t LINE_DTR_RTS = 0x0003;
constexpr size_t IN_SIZE = 512;
constexpr size_t OUT_SIZE = 64;
constexpr size_t REQUEST_DATA_SIZE = 1024;
constexpr uint8_t REOPENS_MAX = 5;          // in a row, with nothing read in between: then the device is left closed
constexpr uint32_t REOPEN_DELAY_MS = 1000;

// 115200 8N1. NEVER 1200 baud with DTR low: that reboots an Arduino R4 into its bootloader.
const uint8_t LINE_CODING[7] = {0x00, 0xC2, 0x01, 0x00, 0, 0, 8};
// ...except to send it there on purpose: rebootToBootloader()
const uint8_t LINE_CODING_BOOTLOADER[7] = {0xB0, 0x04, 0x00, 0x00, 0, 0, 8};
}

bool UsbCdcHost::begin(uint16_t vendor, uint16_t product, DataCallback onData) {
  vendor_ = vendor;
  product_ = product;
  onData_ = onData;
  outDone_ = xSemaphoreCreateBinary();
  requestDone_ = xSemaphoreCreateBinary();
  requestLock_ = xSemaphoreCreateMutex();
  writeLock_ = xSemaphoreCreateMutex();

  usb_host_config_t host = {};
  host.intr_flags = ESP_INTR_FLAG_LEVEL1;
  if (usb_host_install(&host) != ESP_OK) {
    return false;
  }

  usb_host_client_config_t client = {};
  client.max_num_event_msg = 5;
  client.async.client_event_callback = onClientEvent;
  client.async.callback_arg = this;
  if (usb_host_client_register(&client, &client_) != ESP_OK) {
    return false;
  }

  if (usb_host_transfer_alloc(sizeof(usb_setup_packet_t) + sizeof(LINE_CODING), 0, &control_) != ESP_OK ||
      usb_host_transfer_alloc(IN_SIZE, 0, &in_) != ESP_OK || usb_host_transfer_alloc(OUT_SIZE, 0, &out_) != ESP_OK ||
      usb_host_transfer_alloc(sizeof(usb_setup_packet_t) + REQUEST_DATA_SIZE, 0, &request_) != ESP_OK) {
    return false;
  }

  xTaskCreate(libraryTask, "usb_lib", 4096, this, 10, nullptr);
  xTaskCreate(clientTask, "usb_cdc", 4096, this, 9, nullptr);
  return true;
}

void UsbCdcHost::libraryTask(void *) {
  for (;;) {
    uint32_t flags;
    usb_host_lib_handle_events(portMAX_DELAY, &flags);
    if (flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS) {
      usb_host_device_free_all();
    }
  }
}

// Every callback (events and end of transfers) runs from usb_host_client_handle_events() below
void UsbCdcHost::clientTask(void *self) {
  UsbCdcHost &host = *static_cast<UsbCdcHost *>(self);
  for (;;) {
    usb_host_client_handle_events(host.client_, pdMS_TO_TICKS(100));
    if (host.gone_) {
      host.closeDevice();
    }
    // A device closed after a reading that failed: opened again (a device plugged meanwhile comes first, by its NEW_DEV)
    if (host.reopenAddress_ && !host.device_ && !host.newAddress_ && (int32_t)(millis() - host.reopenAtMs_) >= 0) {
      const uint8_t address = host.reopenAddress_;
      host.reopenAddress_ = 0;
      host.openDevice(address);
    }
    if (host.newAddress_ && !host.device_) {
      const uint8_t address = host.newAddress_;
      host.newAddress_ = 0;
      host.openDevice(address);
    }
  }
}

void UsbCdcHost::onClientEvent(const usb_host_client_event_msg_t *event, void *self) {
  UsbCdcHost &host = *static_cast<UsbCdcHost *>(self);
  if (event->event == USB_HOST_CLIENT_EVENT_NEW_DEV) {
    host.newAddress_ = event->new_dev.address;
    host.reopenAddress_ = 0;   // a device just plugged: the one to open again is gone
    host.reopens_ = 0;
  } else if (event->event == USB_HOST_CLIENT_EVENT_DEV_GONE && event->dev_gone.dev_hdl == host.device_) {
    host.connected_ = false;
    host.dfuReady_ = false;
    host.gone_ = true;
  }
}

void UsbCdcHost::setStatus(const char *what, const usb_device_desc_t *device) {
  if (device) {
    snprintf(status_, sizeof(status_), "%04x:%04x %s", device->idVendor, device->idProduct, what);
  } else {
    snprintf(status_, sizeof(status_), "%s", what);
  }
}

void UsbCdcHost::openDevice(uint8_t address) {
  if (usb_host_device_open(client_, address, &device_) != ESP_OK) {
    device_ = nullptr;
    setStatus("a new device could not be opened", nullptr);
    return;
  }
  address_ = address;

  const usb_device_desc_t *device = nullptr;
  const usb_config_desc_t *config = nullptr;

  // The bootloader: its DFU interface only
  if (dfuProduct_ && usb_host_get_device_descriptor(device_, &device) == ESP_OK && device->idVendor == vendor_ &&
      device->idProduct == dfuProduct_) {
    if (usb_host_get_active_config_descriptor(device_, &config) != ESP_OK) {
      setStatus("bootloader: no configuration", device);
    } else if (!findDfuInterface(reinterpret_cast<const uint8_t *>(config), config->wTotalLength, dfu_)) {
      setStatus("bootloader: no DFU interface found", device);
    } else if (dfu_.transferSize > REQUEST_DATA_SIZE) {
      setStatus("bootloader: its blocks are too big", device);
    } else if (usb_host_interface_claim(client_, device_, dfu_.interface, 0) != ESP_OK) {
      setStatus("bootloader: its DFU interface could not be claimed", device);
    } else {
      claimed_ = dfu_.interface;
      dfuReady_ = true;
      char text[48];
      snprintf(text, sizeof(text), "bootloader open (DFU, blocks of %u B)", (unsigned)dfu_.transferSize);
      setStatus(text, device);
      return;
    }
    usb_host_device_close(client_, device_);
    device_ = nullptr;
    return;
  }

  if (usb_host_get_device_descriptor(device_, &device) != ESP_OK || device->idVendor != vendor_ || device->idProduct != product_ ||
      usb_host_get_active_config_descriptor(device_, &config) != ESP_OK ||
      !findCdcInterface(reinterpret_cast<const uint8_t *>(config), config->wTotalLength, cdc_) ||
      usb_host_interface_claim(client_, device_, cdc_.dataInterface, 0) != ESP_OK) {
    setStatus("not opened (not the serial device expected)", device);
    usb_host_device_close(client_, device_);
    device_ = nullptr;
    return;
  }

  claimed_ = cdc_.dataInterface;
  setStatus("serial line open", device);

  // The line coding first; the control lines and the reading follow in onControlDone()
  if (!sendControl(REQUEST_SET_LINE_CODING, 0, LINE_CODING, sizeof(LINE_CODING))) {
    readFailed();   // no callback would come to go on: closed and opened again
  }
}

bool UsbCdcHost::sendControl(uint8_t request, uint16_t value, const uint8_t *data, uint16_t length) {
  usb_setup_packet_t *setup = reinterpret_cast<usb_setup_packet_t *>(control_->data_buffer);
  setup->bmRequestType = 0x21;   // to the interface, class request
  setup->bRequest = request;
  setup->wValue = value;
  setup->wIndex = cdc_.controlInterface;
  setup->wLength = length;
  if (length) {
    memcpy(control_->data_buffer + sizeof(usb_setup_packet_t), data, length);
  }
  control_->num_bytes = sizeof(usb_setup_packet_t) + length;
  control_->device_handle = device_;
  control_->bEndpointAddress = 0;
  control_->callback = onControlDone;
  control_->context = this;
  controlBusy_ = usb_host_transfer_submit_control(client_, control_) == ESP_OK;
  return controlBusy_;
}

void UsbCdcHost::onControlDone(usb_transfer_t *transfer) {
  UsbCdcHost &host = *static_cast<UsbCdcHost *>(transfer->context);
  host.controlBusy_ = false;
  if (host.gone_ || !host.device_ || transfer->status == USB_TRANSFER_STATUS_NO_DEVICE ||
      transfer->status == USB_TRANSFER_STATUS_CANCELED) {
    return;   // an unplug: DEV_GONE follows
  }
  if (transfer->status != USB_TRANSFER_STATUS_COMPLETED) {
    host.readFailed();   // refused (a STALL): without its line coding and DTR the R4 would look connected and stay silent
    return;
  }

  const usb_setup_packet_t *setup = reinterpret_cast<const usb_setup_packet_t *>(transfer->data_buffer);
  if (setup->bRequest == REQUEST_SET_LINE_CODING) {
    if (!host.sendControl(REQUEST_SET_CONTROL_LINE_STATE, LINE_DTR_RTS, nullptr, 0)) {   // the R4 only talks with DTR
      host.readFailed();
    }
    return;
  }

  host.connections_ = host.connections_ + 1;   // before the first data
  host.in_->num_bytes = IN_SIZE;   // a multiple of the packet size
  host.in_->device_handle = host.device_;
  host.in_->bEndpointAddress = host.cdc_.endpointIn;
  host.in_->callback = onInDone;
  host.in_->context = &host;
  host.inBusy_ = usb_host_transfer_submit(host.in_) == ESP_OK;
  host.connected_ = host.inBusy_;
  if (!host.inBusy_) {
    host.readFailed();   // nothing would ever be read
  }
}

void UsbCdcHost::onInDone(usb_transfer_t *transfer) {
  UsbCdcHost &host = *static_cast<UsbCdcHost *>(transfer->context);
  host.inBusy_ = false;
  if (host.gone_ || transfer->status == USB_TRANSFER_STATUS_NO_DEVICE || transfer->status == USB_TRANSFER_STATUS_CANCELED) {
    host.connected_ = false;   // an unplug: DEV_GONE follows
    return;
  }
  if (transfer->status != USB_TRANSFER_STATUS_COMPLETED) {
    host.readFailed();   // an error on the line with the device still there: no DEV_GONE will come
    return;
  }
  if (transfer->actual_num_bytes > 0) {
    host.reopens_ = 0;
    if (host.onData_) {
      host.onData_(transfer->data_buffer, transfer->actual_num_bytes);
    }
  }
  host.inBusy_ = usb_host_transfer_submit(transfer) == ESP_OK;
  if (!host.inBusy_) {
    host.readFailed();   // nothing would be read any more
  }
}

// The reading stopped, or could not start, while the device is still plugged: it is closed by the client task (as if it were gone, once
// its transfers are back) and opened again after REOPEN_DELAY_MS, which gives it new endpoints. Not for ever: a device that keeps failing
// is left closed.
void UsbCdcHost::readFailed() {
  connected_ = false;
  if (reopens_ < REOPENS_MAX) {
    reopens_++;
    reopenAddress_ = address_;
    reopenAtMs_ = millis() + REOPEN_DELAY_MS;
    closeStatus_ = "reading failed: device closed, opened again";
  } else {
    closeStatus_ = "reading failed again and again: device left closed (restart the machine)";
  }
  gone_ = true;
}

void UsbCdcHost::onOutDone(usb_transfer_t *transfer) {
  UsbCdcHost &host = *static_cast<UsbCdcHost *>(transfer->context);
  host.outBusy_ = false;
  xSemaphoreGive(host.outDone_);
}

bool UsbCdcHost::rebootToBootloader() {
  if (!connected_) {
    return false;
  }
  uint8_t coding[sizeof(LINE_CODING_BOOTLOADER)];
  memcpy(coding, LINE_CODING_BOOTLOADER, sizeof(coding));
  // 1200 baud, then DTR low: the sketch restarts into its bootloader (the second request may get no answer: it restarts)
  if (!control(0x21, REQUEST_SET_LINE_CODING, 0, cdc_.controlInterface, coding, sizeof(coding), 1000)) {
    return false;
  }
  control(0x21, REQUEST_SET_CONTROL_LINE_STATE, 0, cdc_.controlInterface, nullptr, 0, 1000);
  return true;
}

void UsbCdcHost::onRequestDone(usb_transfer_t *transfer) {
  UsbCdcHost &host = *static_cast<UsbCdcHost *>(transfer->context);
  host.requestBusy_ = false;
  xSemaphoreGive(host.requestDone_);
}

bool UsbCdcHost::control(uint8_t requestType, uint8_t request, uint16_t value, uint16_t index, uint8_t *data, uint16_t length,
                         uint32_t timeoutMs) {
  if (length > REQUEST_DATA_SIZE) {
    return false;
  }
  xSemaphoreTake(requestLock_, portMAX_DELAY);
  // A request that never came back still holds the transfer: not reused until it does (or the device is gone)
  if (!device_ || gone_ || requestBusy_) {
    xSemaphoreGive(requestLock_);
    return false;
  }
  xSemaphoreTake(requestDone_, 0);

  const bool in = requestType & 0x80;
  usb_setup_packet_t *setup = reinterpret_cast<usb_setup_packet_t *>(request_->data_buffer);
  setup->bmRequestType = requestType;
  setup->bRequest = request;
  setup->wValue = value;
  setup->wIndex = index;
  setup->wLength = length;
  if (!in && length) {
    memcpy(request_->data_buffer + sizeof(usb_setup_packet_t), data, length);
  }
  request_->num_bytes = sizeof(usb_setup_packet_t) + length;
  request_->device_handle = device_;
  request_->bEndpointAddress = 0;
  request_->callback = onRequestDone;
  request_->context = this;
  requestBusy_ = true;
  if (usb_host_transfer_submit_control(client_, request_) != ESP_OK) {
    requestBusy_ = false;
    xSemaphoreGive(requestLock_);
    return false;
  }

  bool done = xSemaphoreTake(requestDone_, pdMS_TO_TICKS(timeoutMs)) == pdTRUE && request_->status == USB_TRANSFER_STATUS_COMPLETED;
  if (done && in) {
    const int got = request_->actual_num_bytes - (int)sizeof(usb_setup_packet_t);
    done = got == length;
    if (done) {
      memcpy(data, request_->data_buffer + sizeof(usb_setup_packet_t), length);
    }
  }
  xSemaphoreGive(requestLock_);
  return done;
}

bool UsbCdcHost::write(const uint8_t *data, size_t length) {
  if (length == 0 || length > OUT_SIZE || writeLock_ == nullptr) {   // (no lock: begin() was never called)
    return false;
  }
  // The device is checked and the transfer submitted under the lock that closeDevice() takes: it cannot be closed in between
  xSemaphoreTake(writeLock_, portMAX_DELAY);
  if (!connected_ || !device_ || gone_ || outBusy_) {
    xSemaphoreGive(writeLock_);
    return false;
  }
  xSemaphoreTake(outDone_, 0);   // forget an end that came too late for the previous write

  memcpy(out_->data_buffer, data, length);
  out_->num_bytes = length;
  out_->device_handle = device_;
  out_->bEndpointAddress = cdc_.endpointOut;
  out_->callback = onOutDone;
  out_->context = this;
  outBusy_ = true;
  if (usb_host_transfer_submit(out_) != ESP_OK) {
    outBusy_ = false;
    xSemaphoreGive(writeLock_);
    return false;
  }
  xSemaphoreGive(writeLock_);   // (outBusy_ keeps closeDevice() away until the transfer comes back)
  return xSemaphoreTake(outDone_, pdMS_TO_TICKS(1000)) == pdTRUE && out_->status == USB_TRANSFER_STATUS_COMPLETED;
}

void UsbCdcHost::closeDevice() {
  // The transfers in flight must come back before the interface can be released: try again on the next pass otherwise
  // The two locks: no write() or control() is between its check of the device and its submit
  if (xSemaphoreTake(writeLock_, 0) != pdTRUE) {
    return;
  }
  if (xSemaphoreTake(requestLock_, 0) != pdTRUE) {
    xSemaphoreGive(writeLock_);
    return;
  }
  if (controlBusy_ || inBusy_ || outBusy_ || requestBusy_) {
    xSemaphoreGive(requestLock_);
    xSemaphoreGive(writeLock_);
    return;
  }
  usb_host_interface_release(client_, device_, claimed_);
  dfuReady_ = false;
  setStatus(closeStatus_ ? closeStatus_ : "device gone", nullptr);
  closeStatus_ = nullptr;
  usb_host_device_close(client_, device_);
  device_ = nullptr;
  gone_ = false;
  xSemaphoreGive(requestLock_);
  xSemaphoreGive(writeLock_);
}
