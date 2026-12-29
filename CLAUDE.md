# Azahar X6 Native: notas para o Claude

Fork pessoal do **Azahar** (emulador de 3DS, sucessor do Citra / Lime3DS), ajustado para o **POCO X6 Pro** do usuário:
Dimensity 8300 Ultra (MT6897), Mali-G615 MC6, HyperOS / Android 16, driver da Arm r44p1, 12 GB de RAM.
O usuário escreve em **português do Brasil**: responda em português.

Objetivo: jogos de 3DS sem queda de fps, com gráficos e texturas certos na Mali. Depois, um recompilador
estático do código ARM11 do jogo (com o JIT do Azahar como reserva) e patches por jogo (60 fps, HD).

Leia primeiro: `docs/ESTADO_ATUAL.md` (onde o trabalho parou).
Projeto irmão com as lições de Mali: `Alanroschel13/x6-native` (`docs/LICOES_MALI_RECOMPS.md`).

## Base
- Importado do `azahar-emu/azahar` commit `bfb6fce` (2026-12-29), num commit único. Licença GPL-2.0-or-later:
  mantenha `license.txt`, os créditos e o aviso de que é um fork modificado.
- Stack: C++ (`src/core`, `src/video_core`, `src/audio_core`), CPU ARM11 pelo dynarmic, GPU PICA200 em Vulkan / OpenGL ES;
  app Android em **Kotlin com Gradle** (`src/android`), código nativo pelo CMake do NDK.
- As dependências são submódulos (`externals/`). O checkout precisa de `submodules: recursive`.

## Como compilar e publicar
- Os builds rodam no GitHub Actions (`.github/workflows/build-apk.yml`). Um push na main dispara o build sozinho.
  Mudanças só em `.md`, `docs/` e `.claude/` não disparam. À mão:
  `gh api -X POST repos/Alanroschel13/azahar-x6-native/actions/workflows/build-apk.yml/dispatches -f ref=main`
- O release sai como `build-<n>`, com o arquivo `AzaharX6.apk`. Confira por REST:
  `gh api repos/Alanroschel13/azahar-x6-native/releases/tags/build-<n>`. GraphQL não funciona nas sessões do Claude Code.
- Push: `git -c push.negotiate=true push`. O aviso "push negotiation failed" é inofensivo.
- Nunca faça commit de keystore. A assinatura usa o cache do Actions, ou os secrets
  `ANDROID_KEYSTORE_B64`, `ANDROID_KEYSTORE_PASS` e `ANDROID_KEY_ALIAS`.
- O pacote é `com.x6native.azahar` e o nome é "Azahar X6". **Não mude o pacote**: o usuário perderia o setup e os saves.

## Regras
- Uma mudança por build, sempre reversível pelo menu de configurações. Meça antes e depois.
- Nunca envie jogos, chaves (`aes_keys.txt`, `seeddb.bin`), firmware ou keystore. O usuário usa o próprio dump.
- O e-mail e os dados pessoais do usuário nunca vão para serviços externos.

## Android Squad (use em toda tarefa Android)
Use a skill **android-squad** (`.claude/skills/android-squad/SKILL.md`). Mudanças em código nativo, assinatura
ou segurança passam pelo agente `android-auditor` (`.claude/agents/android-auditor.md`).
