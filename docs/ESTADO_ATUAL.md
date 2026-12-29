# Estado atual (2026-12-29)

## build-1: base do fork
- Azahar `bfb6fce` importado sem mudanças no núcleo.
- Pacote próprio `com.x6native.azahar`, nome "Azahar X6": instala ao lado do Azahar oficial.
- Só arm64 (o x86_64 saiu do APK).
- CI próprio (`build-apk.yml`), release `build-<n>` com `AzaharX6.apk`; os workflows do upstream foram removidos.

### Padrões novos no Android (todos voltam pelo menu Configurações → Gráficos)
| Ajuste | Azahar | Azahar X6 | Por quê |
|---|---|---|---|
| Precisão rápida dos shaders (`shaders_fast_precision`) | ligada | **desligada** | Calcula a iluminação em 16 bits; no driver da Arm isso quebra a imagem (a mesma lição das chamas brancas do Galar X6) |
| Compilação assíncrona de shaders (`async_shader_compilation`) | desligada | **ligada** | Menos travadas quando aparece um efeito novo |
| Escala de resolução (`resolution_factor`) | 1x (400x240) | **3x** (1200x720) | Imagem nítida na tela do X6 Pro |

Atenção: quem já tem um `config.ini` mantém os valores antigos; os padrões novos valem para uma instalação nova.

## Achados no código do Azahar
- `vk_instance.cpp`: errata da Arm 3809538 já tratada para drivers antes do r44p1 (o X6 Pro está no r44p1).
- `vk_render_manager.cpp`: flush ao fim de cada render pass grande no driver da Arm (segue o guia da Mali).
- `vk_pipeline_cache.cpp`: `has_float16` depende de `shaders_fast_precision`.
- CPU: dynarmic (JIT) em `src/core/arm/dynarmic`.

## Próximos passos
1. Usuário instala o build-1, testa o jogo e diz o que melhorou e o que ainda cai.
2. Escolher o primeiro jogo-alvo.
3. Relatório de desempenho (fps, tempo de CPU e GPU por quadro) e threads nos núcleos fortes (lição do HyperOS no Galar).
4. Recompilador estático ARM11 → C → arm64 do `code.bin`, com o JIT como reserva.
