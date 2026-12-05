package fr.coffee.journal;

import android.content.Context;
import android.hardware.usb.UsbDevice;
import android.hardware.usb.UsbDeviceConnection;
import android.hardware.usb.UsbManager;

import com.hoho.android.usbserial.driver.UsbSerialDriver;
import com.hoho.android.usbserial.driver.UsbSerialPort;
import com.hoho.android.usbserial.driver.UsbSerialProber;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.regex.Pattern;

/** The serial line of the machine (115200 baud): sends one command line and returns the answer, up to its last line. */
final class JournalReader {

    private static final int VENDOR_ARDUINO = 0x2341;
    private static final int BAUD_RATE = 115200;
    private static final long TOTAL_TIMEOUT_MS = 20000;
    private static final long SILENCE_TIMEOUT_MS = 1500;   // an answer that stops before END
    private static final Pattern END = Pattern.compile("(?m)^END\\r?$");            // the journal and the list of settings
    private static final Pattern REPLY = Pattern.compile("(?m)^(OK|ERR) .*\\n");   // a change of one setting

    private JournalReader() {
    }

    /** The Arduino plugged into the phone, or null. */
    static UsbDevice find(Context context) {
        UsbManager manager = (UsbManager) context.getSystemService(Context.USB_SERVICE);
        for (UsbDevice device : manager.getDeviceList().values()) {
            if (device.getVendorId() == VENDOR_ARDUINO) {
                return device;
            }
        }
        return null;
    }

    static boolean complete(String text) {
        return END.matcher(text).find();
    }

    /** Blocks until the answer is there; the access to the device must have been granted. */
    static String exchange(Context context, UsbDevice device, String command) throws IOException, InterruptedException {
        Pattern lastLine = command.startsWith("s ") ? REPLY : END;
        UsbSerialDriver driver = UsbSerialProber.getDefaultProber().probeDevice(device);
        if (driver == null) {
            throw new IOException("this device is not a serial port");
        }

        UsbManager manager = (UsbManager) context.getSystemService(Context.USB_SERVICE);
        UsbDeviceConnection connection = manager.openDevice(device);
        if (connection == null) {
            throw new IOException("the USB device cannot be opened");
        }

        UsbSerialPort port = driver.getPorts().get(0);
        try {
            port.open(connection);
            port.setParameters(BAUD_RATE, 8, UsbSerialPort.STOPBITS_1, UsbSerialPort.PARITY_NONE);
            port.setDTR(true);   // without it the R4 keeps its answer for itself
            Thread.sleep(300);

            port.write((command + "\n").getBytes(StandardCharsets.US_ASCII), 1000);

            StringBuilder text = new StringBuilder();
            byte[] buffer = new byte[4096];
            long start = System.currentTimeMillis();
            long last = start;
            while (System.currentTimeMillis() - start < TOTAL_TIMEOUT_MS) {
                int count = port.read(buffer, 200);
                long now = System.currentTimeMillis();
                if (count > 0) {
                    // the machine sends plain ASCII: a piece never cuts a character in two
                    text.append(new String(buffer, 0, count, StandardCharsets.US_ASCII));
                    last = now;
                    if (lastLine.matcher(text).find()) {
                        break;
                    }
                } else if (text.length() > 0 && now - last > SILENCE_TIMEOUT_MS) {
                    break;
                }
            }
            return text.toString();
        } finally {
            try {
                port.close();   // also closes the connection
            } catch (IOException ignored) {
                connection.close();   // the port never opened
            }
        }
    }
}
