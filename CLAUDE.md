# Cashew 3DS: notas para o Claude

**Cashew 3DS**: emulador de 3DS com identidade própria, fork do **Azahar** (sucessor do Citra / Lime3DS), ajustado para o **POCO X6 Pro** do usuário:
Dimensity 8300 Ultra (MT6897), Mali-G615 MC6, HyperOS / Android 16, driver da Arm r44p1, 12 GB de RAM.
O usuário escreve em **português do Brasil**: responda em português.

**Antes de começar, leia [CONTINUIDADE.md](CONTINUIDADE.md).** A prioridade atual é Pokémon X/Y em tela única e, como objetivo final, um port sem emulação. O APK atual usa emulação e recompilação híbrida. O histórico técnico continua em [docs/ESTADO_ATUAL.md](docs/ESTADO_ATUAL.md).

Atualize o resumo e o diário de CONTINUIDADE.md a cada etapa, inclusive se o trabalho for interrompido. Documente o que foi feito, os arquivos alterados, resultados reais, falhas, links da esteira e o próximo passo. Siga também [AGENTS.md](AGENTS.md).

Projeto irmão com as lições de Mali: `Alanroschel13/x6-native` (`docs/LICOES_MALI_RECOMPS.md`).

## Base
- Importado do `azahar-emu/azahar` commit `bfb6fce` (2026-12-29), num commit único. Licença GPL-2.0-or-later:
  mantenha `license.txt`, os cabeçalhos de copyright dos arquivos e o crédito ao Azahar no Sobre (Colaboradores).
  A marca visível (nome, ícone, cores, links) é do Cashew 3DS; o crédito ao projeto original não sai.
- Stack: C++ (`src/core`, `src/video_core`, `src/audio_core`), CPU ARM11 pelo dynarmic, GPU PICA200 em Vulkan / OpenGL ES;
  app Android em **Kotlin com Gradle** (`src/android`), código nativo pelo CMake do NDK.
- As dependências são submódulos (`externals/`). O checkout precisa de `submodules: recursive`.

## Como compilar e publicar
- Os builds rodam no GitHub Actions (`.github/workflows/build-apk.yml`). Um push na main dispara o build sozinho.
  Mudanças só em `.md`, `docs/` e `.claude/` não disparam. À mão:
  `gh api -X POST repos/Alanroschel13/azahar-x6-native/actions/workflows/build-apk.yml/dispatches -f ref=main`
- O release sai como `build-<n>`, com o arquivo `Cashew3DS.apk`. Confira por REST:
  `gh api repos/Alanroschel13/azahar-x6-native/releases/tags/build-<n>`. GraphQL não funciona nas sessões do Claude Code.
- Push: `git -c push.negotiate=true push`. O aviso "push negotiation failed" é inofensivo.
- Nunca faça commit de keystore. A assinatura usa o cache do Actions, ou os secrets
  `ANDROID_KEYSTORE_B64`, `ANDROID_KEYSTORE_PASS` e `ANDROID_KEY_ALIAS`.
- O pacote é `com.x6native.cashew3ds` e o nome é "Cashew 3DS". **Não mude o pacote**: o usuário perderia o setup e os saves.
- Identidade: a do Cashew Native (`Alanroschel13/cashew-native`): índigo #15173A, cartões #212453, coral #FF6F5B, manga #FFC65C,
  verde #4FDDB8, castanha manga no ícone. Escuro por padrão.
- Medir: linhas `[cashew] pace` no log (`src/core/cashew_pace.cpp`); o usuário manda o log pelo botão Log.

## Regras
- Uma mudança por build, sempre reversível pelo menu de configurações. Meça antes e depois.
- Nunca envie jogos, chaves (`aes_keys.txt`, `seeddb.bin`), firmware ou keystore. O usuário usa o próprio dump.
- O e-mail e os dados pessoais do usuário nunca vão para serviços externos.

## Android Squad (use em toda tarefa Android)
Use a skill **android-squad** (`.claude/skills/android-squad/SKILL.md`). Mudanças em código nativo, assinatura
ou segurança passam pelo agente `android-auditor` (`.claude/agents/android-auditor.md`).
