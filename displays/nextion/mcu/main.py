"""MCU emulator for the simulator: pings the screen, pushes an idle machine status
like main/lib/Display does, and prints the commands the screen sends.

    python main.py [port]
"""
import sys

from nxwright import mcu

END = b"\xff\xff\xff"
READY = 0x88
PAGE = 0x66
CMD_LEAD = 0x7C  # DISPLAY_CMD_LEAD_BYTE
PING_S = 0.5  # DISPLAY_PING_INTERVAL_MS

STATUS = {
    "rpm.txt": '"0"',
    "zOn.val": 1,
    "xOn.val": 1,
    "zPos.txt": '"0.000"',
    "xPos.txt": '"0.000"',
    "modeName.txt": '"GEAR"',
    "ready.val": 1,
    "locked.val": 0,
    "estop.val": 0,
    "homeState.val": 0,
}
# Pushing these keys clicks the hidden sync button, as the firmware does.
SYNC = {
    "modeName.txt": "modeSync",
    "locked.val": "lockSync",
    "estop.val": "estopSync",
    "homeState.val": "layoutSync",
}


def main():
    port = int(sys.argv[1]) if len(sys.argv) > 1 else None
    with mcu.open(listen=port) as line:
        line.timeout = PING_S
        sent = {}
        page = None

        def write(cmd):
            line.write(cmd.encode() + END)

        def push_status():
            for key, value in STATUS.items():
                if sent.get(key) != value:
                    sent[key] = value
                    write("%s=%s" % (key, value))
                    if key in SYNC:
                        write("click %s,1" % SYNC[key])

        pending = b""
        while True:
            pending += line.read_until(END)
            if not pending.endswith(END):
                write("sendme")
                write("linkAge=0")
                continue
            message, pending = pending[:-len(END)], b""
            if not message:
                continue
            if message[0] == READY:
                sent.clear()
                page = 0
                write("bkcmd=2")
                push_status()
            elif message[0] == PAGE and len(message) >= 2:
                if message[1] != page:
                    page = message[1]
                    sent.clear()
                if page == 0:
                    push_status()
            elif message[0] == CMD_LEAD:
                print("cmd: %s" % message[1:].decode(errors="replace"), flush=True)


if __name__ == "__main__":
    try:
        main()
    except mcu.LineClosed:
        pass
