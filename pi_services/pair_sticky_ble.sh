#!/usr/bin/env bash
# One-time BlueZ 6-digit Passkey pairing & bonding helper for reTerminal Sticky v2.8.2+
set -euo pipefail

echo "=== reTerminal Sticky BLE 安全配對助手 (v2.8.2) ==="
echo "1. 請確認 Sticky 停留在 ota_0 畫面（勿進入休眠）。"

SVC_MODE="none"
if systemctl --user is-active --quiet sticky-ble-publisher.service 2>/dev/null; then
  SVC_MODE="user"
  echo "[INFO] 暫停背景 sticky-ble-publisher.service (--user) 以避免搶佔 BLE 連線..."
  systemctl --user stop sticky-ble-publisher.service || true
elif systemctl is-active --quiet sticky-ble-publisher.service 2>/dev/null; then
  SVC_MODE="system"
  echo "[INFO] 暫停背景 sticky-ble-publisher.service 以避免搶佔 BLE 連線..."
  sudo systemctl stop sticky-ble-publisher.service || true
fi

restore_service() {
  if [[ "${SVC_MODE}" == "user" ]]; then
    echo "[INFO] 恢復啟動 sticky-ble-publisher.service (--user)..."
    systemctl --user start sticky-ble-publisher.service >/dev/null 2>&1 || true
  elif [[ "${SVC_MODE}" == "system" ]]; then
    echo "[INFO] 恢復啟動 sticky-ble-publisher.service..."
    sudo systemctl start sticky-ble-publisher.service >/dev/null 2>&1 || true
  fi
}
trap restore_service EXIT

echo "2. 掃描 Sticky BLE 裝置中（約 6 秒）..."
MAC="$(timeout 8 bluetoothctl --timeout 6 scan on 2>/dev/null | grep -i -E 'Sticky|reTerminal' | grep -oE '([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}' | head -n 1 || true)"
if [[ -z "${MAC}" ]]; then
  MAC="$(bluetoothctl devices | grep -i -E 'Sticky|reTerminal' | awk '{print $2}' | head -n 1 || true)"
fi
if [[ -z "${MAC}" ]]; then
  echo "[ERROR] 找不到 Sticky BLE 裝置。請喚醒 Sticky 並確認停留在 ota_0 後重試。"
  exit 1
fi

echo "[INFO] 偵測到 Sticky MAC: ${MAC}"
echo "[INFO] 清除舊版無效配對金鑰（如有）..."
bluetoothctl remove "${MAC}" >/dev/null 2>&1 || true
sleep 1

echo ""
echo ">>> 即將在單一 bluetoothctl 互動工作階段中啟動 KeyboardDisplay Agent 並配對："
echo "    當出現 'Enter passkey (number in 0-999999):' 時，請輸入 Sticky 螢幕上的 6 位數密碼並按 Enter！"
echo "    （整體配對逾時為 45 秒）"
echo ""

python3 - "${MAC}" << 'PY_BT'
import os, pty, select, sys, time

mac = sys.argv[1]
pid, fd = pty.fork()
if pid == 0:
    os.execvp("bluetoothctl", ["bluetoothctl"])

def send_cmd(cmd: str, wait_s: float = 0.6):
    os.write(fd, (cmd + "\n").encode())
    time.sleep(wait_s)

time.sleep(0.8)
send_cmd("power on", 0.5)
send_cmd("agent off", 0.3)
send_cmd("agent KeyboardDisplay", 0.5)
send_cmd("default-agent", 0.5)
send_cmd("scan on", 3.5)
send_cmd("scan off", 0.4)
send_cmd(f"pair {mac}", 0.5)

stdin_fd = sys.stdin.fileno()
acc = b""
deadline = time.time() + 45.0
fail_tokens = (
    b"Failed to pair",
    b"AuthenticationFailed",
    b"AuthenticationCanceled",
    b"AuthenticationTimeout",
    b"not available",
    b"org.bluez.Error",
)
exit_code = 0

while time.time() < deadline:
    r, _, _ = select.select([fd, stdin_fd], [], [], 0.25)
    if fd in r:
        try:
            data = os.read(fd, 4096)
        except OSError:
            break
        if not data:
            break
        sys.stdout.buffer.write(data)
        sys.stdout.buffer.flush()
        acc = (acc + data)[-4096:]
        if b"Pairing successful" in acc:
            send_cmd(f"trust {mac}", 0.6)
            send_cmd("quit", 0.4)
            break
        if any(tok in acc for tok in fail_tokens):
            print("\n[ERROR] 藍芽配對失敗，請確認 Sticky 停留在 ota_0 且輸入正確的 6 位數 PIN 後重試。")
            send_cmd("quit", 0.3)
            exit_code = 1
            break
    if stdin_fd in r:
        line = os.read(stdin_fd, 1024)
        if not line:
            break
        os.write(fd, line)
else:
    print("\n[ERROR] 配對逾時 (45 秒)，自動結束。")
    send_cmd("quit", 0.3)
    exit_code = 1

try:
    os.close(fd)
except OSError:
    pass
os.waitpid(pid, 0)
sys.exit(exit_code)
PY_BT

bluetoothctl trust "${MAC}" >/dev/null 2>&1 || true
bluetoothctl disconnect "${MAC}" >/dev/null 2>&1 || true
echo "[DONE] 配對與授權完成！離開後將自動重啟 sticky-ble-publisher.service。"
