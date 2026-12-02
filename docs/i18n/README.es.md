# reTerminal Sticky — Panel E-Paper Tri-Boot de 32MB, Terminal de Voz IA y Lector E-Book

**Languages**: [繁體中文](../../README.md) | [简体中文](./README.zh-CN.md) | [English](./README.en.md) | [日本語](./README.ja.md) | [한국어](./README.ko.md) | [Español](./README.es.md) | [Deutsch](./README.de.md) | [Français](./README.fr.md)

[![StickyUI Studio Simulator](https://img.shields.io/badge/Live_Simulator-StickyUI_Studio-8A2BE2?logo=github)](https://taurus-agent-hw.github.io/reTerminal_Sticky_v2/)
[![Web USB Flasher](https://img.shields.io/badge/Web_Flasher-USB_One--Click-ff6f00?logo=espressif)](https://taurus-agent-hw.github.io/reTerminal_Sticky_v2/flash/)
[![Buy Me A Coffee](https://img.shields.io/badge/Buy%20Me%20A%20Coffee-taurus.lhw-FFDD00?logo=buy-me-a-coffee&logoColor=black)](https://buymeacoffee.com/taurus.lhw)

Solución integral **Tri-Boot (v2.8.2)** para **Seeed Studio reTerminal Sticky** (ESP32-S3R8, 32MB QSPI Flash, 8MB Octal PSRAM, pantalla e-paper 3.97" 800×480 de 4 niveles de gris), con servicios de Raspberry Pi (Home Assistant / Gemini / BLE) y el diseñador y simulador visual **StickyUI Studio**.

## Arquitectura Tri-Boot (32MB Flash)
| Partición | Offset / Tamaño | Rol y capacidades |
| :--- | :--- | :--- |
| `ota_0` (predet.) | `0x020000` · 4.00 MB | Panel BLE de bajo consumo (reloj, clima, bolsa) + pantalla secundaria USB CH343P + Web Studio AP local |
| `ota_1` | `0x420000` · 4.81 MB | Asistente de voz IA con ESPHome (Gemini) + control domótico Home Assistant en 2 capas |
| `ota_2` | `0x8F0000` · 7.00 MB | Lector e-book CrossMux (EPUB/TXT/XTCH) + notas de voz de 60s en PSRAM |

## Simulador Online y Flasheo USB desde el Navegador (GitHub Pages)
- **StickyUI Studio**: Incluido en `stickyui_studio/` (ver [stickyui_studio/README.md](../../stickyui_studio/README.md)). Al activar GitHub Pages (Source: GitHub Actions) se publica automáticamente el simulador interactivo.
- **Web USB Flasher**: Incluido en `web_flasher/` mediante **ESP Web Tools (WebSerial)** para flashear firmware genérico vía USB-C desde Chrome o Edge de escritorio sin instalar compiladores.

## Inicio rápido
```bash
# 1. Copiar plantillas de configuración (sin contraseñas ni claves privadas en el repositorio)
cp pi_services/.env.example pi_services/.env && chmod 600 pi_services/.env
cp config/stocks.example.json config/stocks.json
cp firmware/ota_1_voice/secrets.yaml.example firmware/ota_1_voice/secrets.yaml && chmod 600 firmware/ota_1_voice/secrets.yaml

# 2. Compilar y flashear los 3 sistemas (Linux / Raspberry Pi)
bash scripts/build_all.sh --slot all
bash scripts/flash_all.sh /dev/ttyACM0

# 3. Compilar StickyUI Studio (requiere Node.js 20.19+)
cd stickyui_studio && npm install && npm run build
```

## Seguridad y Privacidad
Todas las entidades de ejemplo de Home Assistant utilizan identificadores genéricos (`light.living_desk_lamp`, `fan.smart_air_circulator`, `media_player.smart_voice_speaker`) sin números de serie ni credenciales. Consulta la guía completa en [README.en.md](./README.en.md).

## Apoyar al autor (Support)
Si este proyecto te resulta útil, puedes invitar un café al creador para apoyar futuras mejoras:

[![Buy Me A Coffee](https://img.shields.io/badge/Buy%20Me%20A%20Coffee-taurus.lhw-FFDD00?style=for-the-badge&logo=buy-me-a-coffee&logoColor=black)](https://buymeacoffee.com/taurus.lhw)
