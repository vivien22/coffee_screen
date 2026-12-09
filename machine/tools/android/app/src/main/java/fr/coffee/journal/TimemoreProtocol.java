package fr.coffee.journal;

import java.util.Arrays;
import java.util.Locale;

/**
 * The wire protocol of the Timemore Dot (TES017) scale, without Bluetooth: a port of lib/TimemoreDot/src/TimemoreDotProtocol.* of
 * the project esp32_timemore_dot (tested there on the PC, and checked against the Timemore "Black Mirror SCALE BLE Protocol"
 * v1.0.3). Keep both the same.
 *
 * Every frame, in both directions, is big-endian:
 *
 *     A5 5A | class | type | payload length (2 bytes) | payload | CRC (2 bytes)
 *
 * The CRC is CRC-16/MODBUS over all the bytes before it. The commands written to the scale carry it; the notifications of the Dot
 * leave 00 00 there, so the parser trusts the magic bytes and the length only.
 *
 * Written to the command characteristic (FFF2), class 0x03: 0x06 [unit] (0 = gram), 0x08 [01 00] standard weighing mode.
 * Notified on FFF1: 0x01 weight (int32 tenths of g, int16 tenths of g/s, uint16 timer s, overload byte), 0x06 unit.
 */
final class TimemoreProtocol {

    static final int MAGIC_1 = 0xA5;
    static final int MAGIC_2 = 0x5A;
    static final int HEADER_LENGTH = 6;
    static final int TRAILER_LENGTH = 2;
    static final int MAX_PAYLOAD_LENGTH = 64;   // real frames carry 9 bytes at most: longer is a desynchronisation

    static final int CLASS_REPORT = 0x01;
    static final int CLASS_QUERY = 0x02;
    static final int CLASS_COMMAND = 0x03;

    static final int CMD_UNIT = 0x06;
    static final int CMD_MODE = 0x08;
    static final int CMD_TARE = 0x0D;
    static final int REPORT_WEIGHT = 0x01;
    static final int REPORT_UNIT = 0x06;

    static final int UNIT_GRAM = 0x00;
    static final int UNIT_OUNCE = 0x01;

    private TimemoreProtocol() {
    }

    static int crc16(byte[] data, int length) {
        int crc = 0xFFFF;
        for (int i = 0; i < length; i++) {
            crc ^= data[i] & 0xFF;
            for (int bit = 0; bit < 8; bit++) {
                crc = (crc & 1) != 0 ? (crc >>> 1) ^ 0xA001 : crc >>> 1;
            }
        }
        return crc & 0xFFFF;
    }

    static byte[] buildFrame(int frameClass, int type, byte[] payload) {
        byte[] out = new byte[HEADER_LENGTH + payload.length + TRAILER_LENGTH];
        out[0] = (byte) MAGIC_1;
        out[1] = (byte) MAGIC_2;
        out[2] = (byte) frameClass;
        out[3] = (byte) type;
        out[4] = (byte) (payload.length >> 8);
        out[5] = (byte) payload.length;
        System.arraycopy(payload, 0, out, HEADER_LENGTH, payload.length);
        int crc = crc16(out, HEADER_LENGTH + payload.length);
        out[HEADER_LENGTH + payload.length] = (byte) (crc >> 8);
        out[HEADER_LENGTH + payload.length + 1] = (byte) crc;
        return out;
    }

    static byte[] tareCommand() {
        return buildFrame(CLASS_COMMAND, CMD_TARE, new byte[0]);
    }

    static byte[] gramCommand() {
        return buildFrame(CLASS_COMMAND, CMD_UNIT, new byte[] {(byte) UNIT_GRAM});
    }

    static byte[] standardModeCommand() {
        return buildFrame(CLASS_COMMAND, CMD_MODE, new byte[] {0x01, 0x00});
    }

    static final class Frame {
        int frameClass;
        int type;
        byte[] payload;
    }

    /** The notifications are a stream: a frame can be split across packets, or share one with the next. feed(), then next() until null. */
    static final class FrameParser {
        private final byte[] buffer = new byte[512];   // a packet of 244 bytes with several frames, after the start of one
        private int length = 0;

        void reset() {
            length = 0;
        }

        void feed(byte[] data) {
            int from = Math.max(0, data.length - buffer.length);   // more than the buffer: only the end can start a frame
            int count = data.length - from;
            if (length + count > buffer.length) {
                drop(length + count - buffer.length);   // the oldest bytes go
            }
            System.arraycopy(data, from, buffer, length, count);
            length += count;
        }

        Frame next() {
            for (;;) {
                int skip = 0;
                while (skip < length && (buffer[skip] & 0xFF) != MAGIC_1) {
                    skip++;
                }
                drop(skip);
                if (length < HEADER_LENGTH + TRAILER_LENGTH) {
                    return null;
                }
                int payloadLength = ((buffer[4] & 0xFF) << 8) | (buffer[5] & 0xFF);
                if ((buffer[1] & 0xFF) != MAGIC_2 || payloadLength > MAX_PAYLOAD_LENGTH) {
                    drop(1);   // not a frame start after all
                    continue;
                }
                int total = HEADER_LENGTH + payloadLength + TRAILER_LENGTH;
                if (length < total) {
                    return null;   // the rest is still to come
                }
                Frame frame = new Frame();
                frame.frameClass = buffer[2] & 0xFF;
                frame.type = buffer[3] & 0xFF;
                frame.payload = Arrays.copyOfRange(buffer, HEADER_LENGTH, HEADER_LENGTH + payloadLength);
                drop(total);
                return frame;
            }
        }

        private void drop(int count) {
            if (count <= 0) {
                return;
            }
            if (count >= length) {
                length = 0;
                return;
            }
            System.arraycopy(buffer, count, buffer, 0, length - count);
            length -= count;
        }
    }

    private static boolean isReport(Frame frame) {
        return frame.frameClass == CLASS_REPORT || frame.frameClass == CLASS_QUERY;
    }

    static final class Weight {
        float grams;
        float gramsPerSecond;
        boolean overload;
    }

    /** The weight report, or null if the frame is not one */
    static Weight decodeWeight(Frame frame) {
        if (!isReport(frame) || frame.type != REPORT_WEIGHT || frame.payload.length < 8) {
            return null;
        }
        byte[] p = frame.payload;
        int raw = ((p[0] & 0xFF) << 24) | ((p[1] & 0xFF) << 16) | ((p[2] & 0xFF) << 8) | (p[3] & 0xFF);   // signed
        short flow = (short) (((p[4] & 0xFF) << 8) | (p[5] & 0xFF));
        Weight weight = new Weight();
        weight.grams = raw / 10.0f;
        weight.gramsPerSecond = flow / 10.0f;
        weight.overload = p.length >= 9 && (p[8] & 0x01) != 0;
        return weight;
    }

    /** The unit of a unit report, or -1 if the frame is not one */
    static int decodeUnit(Frame frame) {
        if (!isReport(frame) || frame.type != REPORT_UNIT || frame.payload.length != 1 || (frame.payload[0] & 0xFF) > UNIT_OUNCE) {
            return -1;
        }
        return frame.payload[0] & 0xFF;
    }

    /**
     * Keeps the scale in grams: the weight is only right in that unit. While wrongUnit() the samples are not used and "gram" is sent
     * each time shouldSendGram() says so (at once, then every second). Released by a "gram" unit report or the scale accepting the
     * command.
     */
    static final class UnitGuard {
        static final long RETRY_MS = 1000;
        private boolean wrongUnit = false;
        private boolean sent = false;
        private long sentMs = 0;

        void reset() {
            wrongUnit = false;
            sent = false;
        }

        void onFrame(Frame frame) {
            int unit = decodeUnit(frame);
            if (unit >= 0) {
                wrongUnit = unit != UNIT_GRAM;
            } else if (frame.frameClass == CLASS_COMMAND && frame.type == CMD_UNIT && frame.payload.length == 1
                    && frame.payload[0] == 0x01) {
                wrongUnit = false;   // the scale accepted "gram"
            }
        }

        boolean wrongUnit() {
            return wrongUnit;
        }

        boolean shouldSendGram(long nowMs) {
            if (!wrongUnit) {
                sent = false;
                return false;
            }
            if (sent && nowMs - sentMs < RETRY_MS) {
                return false;
            }
            sent = true;
            sentMs = nowMs;
            return true;
        }
    }

    /** The name the Dot advertises: "TIMEMORE_Dot..." (any case), or the model code "TES017" in it */
    static boolean isDotName(String name) {
        if (name == null) {
            return false;
        }
        String lower = name.toLowerCase(Locale.ROOT);
        return lower.startsWith("timemore_dot") || lower.contains("tes017");
    }
}
