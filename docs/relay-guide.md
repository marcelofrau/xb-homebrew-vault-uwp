# XB Homebrew Vault — Companion Relay Pairing Guide

**Languages:** [English](#english) · [Português (Brasil)](#português-brasil) · [Español](#español)

---

## English

### Why does the Xbox app pair with XB Homebrew Vault Desktop / Android?

On **Xbox Series X|S Developer Mode**, apps running inside the Xbox UWP sandbox cannot register newly installed packages for `XBOX\DefaultAccount` — only the console's **Xbox Device Portal** has permission to do that. Without `DefaultAccount` registration, newly installed apps do not appear in Dev Home and cannot be launched.

**Companion Relay Mode** solves this cleanly with **zero SSH, zero PowerShell scripts, and zero reboot resets**:

1. **Browse, search, download, extract `.zip`, and pick USB/URL packages** right on your TV inside **XB Homebrew Vault (Xbox)**.
2. **XB Homebrew Vault v3.0.0+ on PC (Windows / Linux / macOS) or Android** automatically starts its built-in **Relay Mode** as soon as you connect to your Xbox — and pairs automatically over your local Wi-Fi/LAN!
3. Once paired, **Install, Update, Uninstall, and Self-Update** unlock right on your TV, and every app appears in Dev Home and launches normally.

### How to pair (3 quick steps)

1. **Open XB Homebrew Vault (`v3.0.0+`)** on your **PC** or **Android phone** connected to the **same Wi-Fi / LAN** as your Xbox.
2. **Connect to your Xbox** as usual (Device Portal IP + username/password). Relay Mode starts automatically — you will see **`Relay active`** in the companion app.
3. **Open XB Homebrew Vault on your Xbox.** Within a second, both apps discover each other automatically and the top bar on your TV switches to **`Relay: <Your PC / Phone>`**.
   - *Tip:* If your router blocks local discovery, press **Scan for Companion** in **Settings → Install** on the Xbox, or reconnect in the PC/Android app (it pushes the pairing directly to the Xbox).

### Download the Companion App (PC & Android)

- **GitHub Releases:** <https://github.com/marcelofrau/xb-homebrew-vault/releases/latest>

### What works without a Companion connected?

- Browsing and searching the full Emulation Revival catalog
- Viewing app details, links, and QR codes
- Viewing all installed apps and checking for updates
- Launching apps already installed on your console

---

## Português (Brasil)

### Por que o app do Xbox pareia com o XB Homebrew Vault Desktop / Android?

No **Xbox Series X|S Developer Mode**, aplicativos rodando dentro da sandbox UWP do console não têm permissão para registrar novos pacotes na conta `XBOX\DefaultAccount` — apenas o **Xbox Device Portal** consegue fazer isso. Sem o registro em `DefaultAccount`, apps recém-instalados não aparecem no Dev Home e não abrem.

O **Modo Relay (Companion)** resolve isso de forma limpa, **sem SSH, sem scripts e sobrevivendo a reinicializações**:

1. Você continua navegando no catálogo, pesquisando, baixando, extraindo `.zip` e escolhendo pacotes via **URL ou USB (`E:\xb-vault\install`)** direto na TV pelo **XB Homebrew Vault (Xbox)**.
2. O **XB Homebrew Vault v3.0.0+ no PC (Windows / Linux / macOS) ou Android** ativa o **Modo Relay** automaticamente assim que conecta no seu Xbox — e os dois apps se reconhecem sozinhos na rede local!
3. Assim que pareados, **Instalar, Atualizar, Desinstalar e Auto-Atualizar** são liberados na TV, e todos os apps aparecem no Dev Home e abrem normalmente.

### Como parear (3 passos rápidos)

1. **Abra o XB Homebrew Vault (`v3.0.0+`)** no seu **PC** ou **celular Android** conectado na **mesma rede Wi-Fi / cabo** que o Xbox.
2. **Conecte no seu Xbox** normalmente (IP do Device Portal + usuário/senha). O Modo Relay liga automaticamente — aparecerá **`Relay ativo`** no app companion.
3. **Abra o XB Homebrew Vault no Xbox.** Em cerca de 1 segundo, os dois apps se descobrem automaticamente e a barra superior da TV passa a mostrar **`Relay: <Nome do PC / Celular>`**.
   - *Dica:* Se o seu roteador bloquear descoberta UDP local, basta usar **Buscar Companion** em **Ajustes → Instalar** no Xbox ou reconectar no app do PC/Android (ele envia o pareamento diretamente para o IP do Xbox).

### Baixar o Companion (PC e Android)

- **Releases no GitHub:** <https://github.com/marcelofrau/xb-homebrew-vault/releases/latest>

### O que funciona mesmo sem o Companion conectado?

- Navegar e pesquisar todo o catálogo Emulation Revival
- Ver detalhes, descrições, links e QR codes dos apps
- Listar todos os apps instalados e verificar atualizações disponíveis
- Abrir apps que já estão instalados no console

---

## Español

### ¿Por qué la app de Xbox se empareja con XB Homebrew Vault Desktop / Android?

En **Xbox Series X|S Developer Mode**, las aplicaciones UWP dentro del sandbox de la consola no tienen permiso para registrar nuevos paquetes en la cuenta `XBOX\DefaultAccount` — solo **Xbox Device Portal** puede hacerlo. Sin el registro en `DefaultAccount`, las apps recién instaladas no aparecen en Dev Home y no se pueden abrir.

El **Modo Relay (Companion)** resuelve esto de forma limpia, **sin SSH, sin scripts y sobreviviendo a reinicios**:

1. Sigues explorando el catálogo, buscando, descargando, extrayendo `.zip` y eligiendo paquetes por **URL o USB (`E:\xb-vault\install`)** directamente en tu TV desde **XB Homebrew Vault (Xbox)**.
2. **XB Homebrew Vault v3.0.0+ en PC (Windows / Linux / macOS) o Android** inicia el **Modo Relay** automáticamente al conectarse a tu Xbox — y ambas apps se reconocen solas en tu red local.
3. Una vez emparejadas, **Instalar, Actualizar, Desinstalar y Auto-actualizar** se desbloquean en la TV, y todas las apps aparecen en Dev Home y se abren con normalidad.

### Cómo emparejar (3 pasos rápidos)

1. **Abre XB Homebrew Vault (`v3.0.0+`)** en tu **PC** o **teléfono Android** conectado a la **misma red Wi-Fi / LAN** que la Xbox.
2. **Conéctate a tu Xbox** como siempre (IP de Device Portal + usuario/contraseña). El Modo Relay se activa automáticamente y verás **`Relay activo`** en la app companion.
3. **Abre XB Homebrew Vault en tu Xbox.** En un segundo ambas apps se descubren solas y la barra superior del TV mostrará **`Relay: <Tu PC / Teléfono>`**.
   - *Consejo:* Si tu router bloquea el descubrimiento UDP local, pulsa **Buscar Companion** en **Ajustes → Instalar** en la Xbox, o vuelve a conectar desde la app de PC/Android (envía el emparejamiento directamente a la IP de la Xbox).

### Descargar la app Companion (PC y Android)

- **Lanzamientos en GitHub:** <https://github.com/marcelofrau/xb-homebrew-vault/releases/latest>

### ¿Qué funciona sin un Companion conectado?

- Explorar y buscar todo el catálogo de Emulation Revival
- Ver detalles, enlaces y códigos QR de las aplicaciones
- Ver las apps instaladas y comprobar si hay actualizaciones
- Abrir las aplicaciones que ya están instaladas en la consola
