# reTerminal Sticky — 32MB 트리플 부팅 전자잉크 대시보드 · AI 음성 단말기 · 전자책 리더

**Languages**: [繁體中文](../../README.md) | [简体中文](./README.zh-CN.md) | [English](./README.en.md) | [日本語](./README.ja.md) | [한국어](./README.ko.md) | [Español](./README.es.md) | [Deutsch](./README.de.md) | [Français](./README.fr.md)

[![StickyUI Studio Simulator](https://img.shields.io/badge/Live_Simulator-StickyUI_Studio-8A2BE2?logo=github)](https://taurus-agent-hw.github.io/reTerminal_Sticky_v2/)
[![Web USB Flasher](https://img.shields.io/badge/Web_Flasher-USB_One--Click-ff6f00?logo=espressif)](https://taurus-agent-hw.github.io/reTerminal_Sticky_v2/flash/)
[![Buy Me A Coffee](https://img.shields.io/badge/Buy%20Me%20A%20Coffee-taurus.lhw-FFDD00?logo=buy-me-a-coffee&logoColor=black)](https://buymeacoffee.com/taurus.lhw)

**Seeed Studio reTerminal Sticky**(ESP32-S3R8, 32MB QSPI Flash, 8MB Octal PSRAM, 3.97인치 800×480 4단계 그레이스케일 전자잉크)를 위한 **Tri-Boot(v2.8.2) 커스텀 펌웨어**, Raspberry Pi 백엔드, 그리고 브라우저 기반 UI 디자이너/시뮬레이터 **StickyUI Studio** 통합 프로젝트입니다.

## Tri-Boot 파티션 구조 (32MB Flash)
| 파티션 | 오프셋 / 크기 | 역할 및 핵심 기능 |
| :--- | :--- | :--- |
| `ota_0` (기본) | `0x020000` · 4.00 MB | BLE 저전력 시계·날씨·주식 대시보드 + CH343P USB 보조 모니터 + 로컬 AP 웹 설정 |
| `ota_1` | `0x420000` · 4.81 MB | ESPHome AI 음성 비서(Gemini 연동) + Home Assistant 2단계 스마트홈 제어 |
| `ota_2` | `0x8F0000` · 7.00 MB | CrossMux 전자책 리더(EPUB/TXT/XTCH) + 60초 PSRAM 분할 음성 메모 |

## 온라인 시뮬레이터 및 웹 USB 플래셔 (GitHub Pages)
- **StickyUI Studio**: `stickyui_studio/` 포함([stickyui_studio/README.md](../../stickyui_studio/README.md) 참조). GitHub Pages(Source: GitHub Actions)를 활성화하면 브라우저에서 3개 파티션 UI를 즉시 시뮬레이션할 수 있습니다.
- **웹 USB 플래셔**: `web_flasher/`(ESP Web Tools / WebSerial)를 통해 데스크톱 Chrome / Edge에서 USB-C 연결만으로 공용 펌웨어를 바로 플래싱할 수 있습니다.

## 빠른 시작
```bash
# 1. 설정 템플릿 복사 (민감한 비밀번호나 API 키는 저장소에 포함되지 않음)
cp pi_services/.env.example pi_services/.env && chmod 600 pi_services/.env
cp config/stocks.example.json config/stocks.json
cp firmware/ota_1_voice/secrets.yaml.example firmware/ota_1_voice/secrets.yaml && chmod 600 firmware/ota_1_voice/secrets.yaml

# 2. 펌웨어 빌드 및 플래싱 (Linux / Raspberry Pi)
bash scripts/build_all.sh --slot all
bash scripts/flash_all.sh /dev/ttyACM0

# 3. StickyUI Studio 빌드 (Node.js 20.19+ 필요)
cd stickyui_studio && npm install && npm run build
```

## 보안 및 개인정보 보호
모든 Home Assistant 예제 엔티티는 일반 이름(`light.living_desk_lamp`, `fan.smart_air_circulator` 등)으로 익명화되어 있으며 하드웨어 시리얼 번호나 인증 키가 포함되어 있지 않습니다. 전체 문서는 [README.en.md](./README.en.md)를 참고하세요.

## 개발자 후원 (Support)
이 프로젝트가 도움이 되셨다면 커피 한 잔으로 지속적인 개발을 응원해 주세요:

[![Buy Me A Coffee](https://img.shields.io/badge/Buy%20Me%20A%20Coffee-taurus.lhw-FFDD00?style=for-the-badge&logo=buy-me-a-coffee&logoColor=black)](https://buymeacoffee.com/taurus.lhw)
