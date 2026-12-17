"""[INPUT]: HiFi 序列号、无线网络名称和终端隐藏输入的密码。
[OUTPUT]: 仅向指定设备的 NVS 写入一次配网数据。
[POS]: 首次配置工具。后续联网与授时不依赖串口。
[PROTOCOL]: Update this header on change, then check AGENTS.md
"""
import argparse
import getpass
import sys
import time
import serial
from serial.tools.list_ports import comports


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("serial")
    parser.add_argument("ssid")
    args = parser.parse_args()
    name = args.serial.lower().replace(":", "")
    ports = [p.device for p in comports()
             if name and (p.serial_number or "").lower().replace(":", "") == name]
    ssid = args.ssid.encode()
    if len(ports) != 1 or not sys.stdin.isatty():
        parser.error("请在交互终端连接唯一指定的设备")
    if not 1 <= len(ssid) <= 32 or any(c in ssid for c in b'\0\t\r\n'):
        parser.error("请检查网络名称")
    with serial.Serial(ports[0], 115200, timeout=.3, exclusive=True) as port:
        port.reset_input_buffer()
        if b" net=" not in port.read_until(b" net=", 24000):
            deadline = time.monotonic() + 4
            while b" net=" not in port.readline():
                if time.monotonic() > deadline:
                    parser.error("未检测到支持配网的珠峰固件")
        secret = getpass.getpass("Wi-Fi password: ").encode()
        if not 8 <= len(secret) <= 63 or any(c in secret for c in b'\0\r\n'):
            parser.error("请检查 WPA 密码")
        port.write(b'\n@NET,' + ssid + b'\t' + secret + b'\n')
        del secret
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline:
            if b"summit_net: station stored" in port.readline():
                print("已写入设备，等待联网")
                return
        parser.error("设备未确认保存")


if __name__ == "__main__":
    main()
