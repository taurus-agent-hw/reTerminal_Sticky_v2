# reTerminal Sticky — Tableau de bord E-Paper Tri-Boot 32 Mo, Terminal Vocal IA et Liseuse

**Languages**: [繁體中文](../../README.md) | [简体中文](./README.zh-CN.md) | [English](./README.en.md) | [日本語](./README.ja.md) | [한국어](./README.ko.md) | [Español](./README.es.md) | [Deutsch](./README.de.md) | [Français](./README.fr.md)

[![StickyUI Studio Simulator](https://img.shields.io/badge/Live_Simulator-StickyUI_Studio-8A2BE2?logo=github)](https://taurus-agent-hw.github.io/reTerminal_Sticky_v2/)
[![Web USB Flasher](https://img.shields.io/badge/Web_Flasher-USB_One--Click-ff6f00?logo=espressif)](https://taurus-agent-hw.github.io/reTerminal_Sticky_v2/flash/)
[![Buy Me A Coffee](https://img.shields.io/badge/Buy%20Me%20A%20Coffee-taurus.lhw-FFDD00?logo=buy-me-a-coffee&logoColor=black)](https://buymeacoffee.com/taurus.lhw)

Solution complète **Tri-Boot (v2.8.2)** pour **Seeed Studio reTerminal Sticky** (ESP32-S3R8, 32 Mo Flash QSPI, 8 Mo PSRAM Octal, écran e-paper 3,97" 800×480 4 niveaux de gris), avec services Raspberry Pi (Home Assistant / Gemini / BLE) et l'éditeur/simulateur visuel **StickyUI Studio**.

## Architecture Tri-Boot (32 Mo Flash)
| Partition | Offset / Taille | Rôle et fonctionnalités |
| :--- | :--- | :--- |
| `ota_0` (défaut) | `0x020000` · 4.00 Mo | Tableau de bord BLE basse consommation (horloge, météo, bourse) + écran secondaire USB CH343P + AP Web Studio local |
| `ota_1` | `0x420000` · 4.81 Mo | Assistant vocal IA ESPHome (Gemini) + contrôle domotique Home Assistant à 2 niveaux |
| `ota_2` | `0x8F0000` · 7.00 Mo | Liseuse CrossMux (EPUB/TXT/XTCH) + notes vocales 60s en PSRAM |

## Simulateur en ligne & Flashage USB via Navigateur (GitHub Pages)
- **StickyUI Studio** : Inclus dans `stickyui_studio/` (voir [stickyui_studio/README.md](../../stickyui_studio/README.md)). Activez GitHub Pages (Source : GitHub Actions) pour publier le simulateur interactif.
- **Web USB Flasher** : Inclus dans `web_flasher/` via **ESP Web Tools (WebSerial)** afin de flasher le firmware générique en USB-C directement depuis Chrome ou Edge sur ordinateur.

## Démarrage rapide
```bash
# 1. Copier les modèles de configuration (aucun mot de passe ni clé API dans le dépôt)
cp pi_services/.env.example pi_services/.env && chmod 600 pi_services/.env
cp config/stocks.example.json config/stocks.json
cp firmware/ota_1_voice/secrets.yaml.example firmware/ota_1_voice/secrets.yaml && chmod 600 firmware/ota_1_voice/secrets.yaml

# 2. Compiler et flasher les 3 systèmes (Linux / Raspberry Pi)
bash scripts/build_all.sh --slot all
bash scripts/flash_all.sh /dev/ttyACM0

# 3. Compiler StickyUI Studio (Node.js 20.19+ requis)
cd stickyui_studio && npm install && npm run build
```

## Sécurité et Confidentialité
Toutes les entités Home Assistant d'exemple utilisent des noms génériques (`light.living_desk_lamp`, `fan.smart_air_circulator`, `media_player.smart_voice_speaker`), sans numéro de série matériel ni identifiant privé. Documentation complète : [README.en.md](./README.en.md).

## Soutenir l'auteur (Support)
Si ce projet vous est utile, vous pouvez offrir un café à l'auteur pour soutenir son développement :

[![Buy Me A Coffee](https://img.shields.io/badge/Buy%20Me%20A%20Coffee-taurus.lhw-FFDD00?style=for-the-badge&logo=buy-me-a-coffee&logoColor=black)](https://buymeacoffee.com/taurus.lhw)
