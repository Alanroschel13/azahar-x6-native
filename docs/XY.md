# Pokémon X/Y no Cashew

O APK atual usa o núcleo de emulação. Ainda não existe um executável independente que inicie uma partida de X/Y. A mudança tem dois produtos com dependências diferentes.

## Componentes independentes

O alvo CMake em src/xy compila o controle de cenas e ações, validação de integrantes e leitura de arquivos GARC já acessíveis. Não precisa de uma ROM, do núcleo do Cashew, de Dynarmic ou do tradutor ARM11. A biblioteca não abre por si só um jogo. O teste usa dados sintéticos. Para rodar em uma máquina com CMake 3.20 e C++20:

```sh
cmake -S src/xy -B build-xy
cmake --build build-xy
ctest --test-dir build-xy --output-on-failure
```

Ainda faltam a leitura de recursos de uma edição real, a lógica do mapa e eventos, o combate, os modelos, a renderização, o áudio e o salvamento independentes. O critério para chamar o jogo de nativo é iniciar uma partida, caminhar, lutar, salvar e reabrir o jogo em um pacote que nem sequer vincule o emulador. As contagens de blocos traduzidos do emulador não demonstram esse resultado.

## Integração experimental do Android

Com Vulkan e Tela única, DllField habilita o atalho X. Ao abrir o menu, Equipe e Bolsa encaminham toques à grade do jogo. Menu do jogo revela a tela tátil original, inclusive se a grade desta edição for diferente. B volta. O menu do emulador ainda permite alternar o painel. Os comandos de batalha recebem ações por toque e os golpes mantêm a imagem localizada de cada opção. A escolha da cena de comandos ou golpes ainda usa a detecção de cor do Vulkan. Os toques duram até quatro leituras HID e são descartados quando a cena muda.

A fonte das referências para os valores de combate é [Citra-Tracker, citra-updater.py](https://github.com/accruenewblue/Citra-Tracker/blob/4882d51c4a3df4b5235355cc71e5b45c7ae9fbe7/citra-updater.py). O adaptador xy_bridge lê os campos simples de nível, HP e PP, quando disponíveis. Recusa estruturas com valores inválidos e candidatos simultâneos. Não escreve na memória do jogo. Os cartões no menu são a última amostra da batalha, podem ficar desatualizados fora dela e não identificam a espécie ou o nome. A interface funciona sem cartões se a leitura falhar. Os perfis de memória e as coordenadas de Equipe e Bolsa precisam de teste em X e em Y. Não se deve inferir que todos os jogos usam essas posições.

## Teste no aparelho

1. No mapa, abrir X pelo controle e pela tela. Testar Equipe, Bolsa, Menu do jogo e o retorno com B.
2. Entrar em uma batalha selvagem. Aguardar os controles e testar Lutar, seta de retorno, Bolsa e Time. Verificar se um toque rápido em Lutar não seleciona o primeiro golpe.
3. Escolher um golpe e confirmar que os botões desaparecem durante o ataque. Comparar nível, HP e PP com o resumo do jogo ao voltar ao mapa.
4. Repetir com um treinador e uma troca. Abrir outro título para verificar que os cartões anteriores foram descartados.
