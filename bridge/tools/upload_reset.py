# PlatformIO extra script: start the program after the upload.
#
# The ESP32-S3 NANO board is used through the native USB port of the chip. The reset that esptool does after the upload (hard_reset, by RTS)
# leaves the chip in its bootloader ("waiting for download"): it only starts after a press on the RST button. This script resets the chip
# itself, with DTR and RTS set low BEFORE the port is opened (the transient DTR of a normal open makes the chip enter its bootloader again),
# then pulses RTS once.
import time

Import("env")  # noqa: F821  (provided by PlatformIO)


def reset_chip(source, target, env):  # noqa: ANN001
    try:
        import serial
        import serial.tools.list_ports as list_ports
    except ImportError:
        print("upload_reset: pyserial not found, press RST to start the program")
        return
    port = env.subst("$UPLOAD_PORT")
    for attempt in range(8):   # the board can enumerate again after the upload
        candidates = [port] if port else [p.device for p in list_ports.comports() if p.vid == 0x303A]
        for name in candidates:
            try:
                link = serial.Serial()
                link.port = name
                link.baudrate = 115200
                link.dtr = False
                link.rts = False
                link.open()
                time.sleep(0.1)
                link.rts = True
                time.sleep(0.2)
                link.rts = False
                time.sleep(0.1)
                link.close()
                print("upload_reset: the board was reset on %s, the program starts" % name)
                return
            except (serial.SerialException, OSError):
                pass
        time.sleep(0.5)
    print("upload_reset: could not reset the board, press RST to start the program")


env.AddPostAction("upload", reset_chip)  # noqa: F821
