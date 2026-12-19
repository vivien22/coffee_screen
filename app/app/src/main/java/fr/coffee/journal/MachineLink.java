package fr.coffee.journal;

import android.content.Context;
import android.hardware.usb.UsbDevice;
import android.hardware.usb.UsbDeviceConnection;
import android.hardware.usb.UsbManager;

import com.hoho.android.usbserial.driver.UsbSerialDriver;
import com.hoho.android.usbserial.driver.UsbSerialPort;
import com.hoho.android.usbserial.driver.UsbSerialProber;
import com.hoho.android.usbserial.util.SerialInputOutputManager;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.Locale;
import java.util.regex.Pattern;

/**
 * The serial line of the machine (115200 baud), open from Connect to Disconnect: sends one command line and returns the answer, up
 * to its last line. Its methods block: they are all called from the same background thread.
 *
 * The line is read all the time by a reader of the library (SerialInputOutputManager), as Serial USB Terminal does, never by a
 * read with a time limit: with those reads the board restarted (2026-12-05), Serial USB Terminal read the same journal without it.
 */
final class MachineLink {

    private static final int VENDOR_ARDUINO = 0x2341;
    private static final int BAUD_RATE = 115200;
    private static final long TOTAL_TIMEOUT_MS = 20000;
    private static final long SILENCE_TIMEOUT_MS = 1500;   // an answer that stops before END
    private static final int WEIGHT_WRITE_TIMEOUT_MS = 200;   // a weight that cannot go is dropped: the next one comes 100 ms later
    private static final Pattern END = Pattern.compile("(?m)^END\\r?$");            // the journal and the list of settings
    private static final Pattern HEAT = Pattern.compile("(?m)^HEAT .*\\n");           // the temperature and the boiler
    private static final Pattern REPLY = Pattern.compile("(?m)^(OK|ERR) .*\\n");   // a change of one setting

    private final UsbSerialPort port;
    private final SerialInputOutputManager reader;
    private final StringBuilder received = new StringBuilder();   // what the reader got; guarded by itself
    private volatile Exception readError;
    private final StringBuilder line = new StringBuilder();   // the line being received, looked at for TARE (reader thread)

    private MachineLink(UsbSerialPort port, Runnable onTare) {
        this.port = port;
        reader = new SerialInputOutputManager(port, new SerialInputOutputManager.Listener() {
            @Override
            public void onNewData(byte[] data) {
                // the machine sends plain ASCII: a piece never cuts a character in two
                synchronized (received) {
                    received.append(new String(data, StandardCharsets.US_ASCII));
                }
                // The line TARE: the machine asks for a tare of the scale (its start button, a short push of its encoder)
                for (byte b : data) {
                    if (b == '\n' || b == '\r') {
                        if (line.length() == 4 && line.toString().equals("TARE")) {
                            onTare.run();
                        }
                        line.setLength(0);
                    } else if (line.length() < 8) {
                        line.append((char) b);
                    }
                }
            }

            @Override
            public void onRunError(Exception e) {
                readError = e;   // the device is gone (unplugged, restarted)
            }
        });
        reader.start();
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

    /** Opens the port; the access to the device must have been granted. onTare runs on the reader thread. */
    static MachineLink open(Context context, UsbDevice device, Runnable onTare) throws IOException, InterruptedException {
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
        } catch (IOException e) {
            connection.close();
            throw e;
        }
        return new MachineLink(port, onTare);
    }

    String exchange(String command) throws IOException, InterruptedException {
        Pattern lastLine = command.equals("h") ? HEAT : command.startsWith("s ") && !command.matches("s @[0-7]") ? REPLY : END;   // "s @4" is a list

        // what is left of an earlier answer is not part of this one
        synchronized (received) {
            received.setLength(0);
        }

        port.write((command + "\n").getBytes(StandardCharsets.US_ASCII), 1000);

        long start = System.currentTimeMillis();
        long last = start;
        int length = 0;
        while (System.currentTimeMillis() - start < TOTAL_TIMEOUT_MS) {
            if (readError != null) {
                throw new IOException(readError.getMessage());
            }
            Thread.sleep(20);
            long now = System.currentTimeMillis();
            synchronized (received) {
                if (received.length() != length) {
                    length = received.length();
                    last = now;
                    // only the end is looked at: the journal is long, the check must stay fast
                    if (lastLine.matcher(received.substring(Math.max(0, length - 120))).find()) {
                        break;
                    }
                } else if (length > 0 && now - last > SILENCE_TIMEOUT_MS) {
                    break;
                }
            }
        }
        synchronized (received) {
            return received.toString();
        }
    }

    /**
     * A weight of the scale for the machine: the line "w 36.4" (src/console/SerialConsole.h). No answer: nothing is read. May be called
     * from another thread than exchange(): the writes of the library are serialised, and the line is one write, never cut by a command.
     */
    void sendWeight(float grams) throws IOException {
        String line = String.format(Locale.ROOT, "w %.1f\n", grams);
        port.write(line.getBytes(StandardCharsets.US_ASCII), WEIGHT_WRITE_TIMEOUT_MS);
    }

    void close() {
        reader.stop();
        try {
            port.close();   // also closes the connection
        } catch (IOException ignored) {
            // the device is gone
        }
    }
}
