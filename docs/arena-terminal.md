# Arena Terminal

O Terminal é o mapa padrão do Marau6. A rodada começa no **Hangar**, onde há suprimentos básicos e uma antepara que corta a visão direta da entrada. Na **Triagem**, as caixas de carga oferecem cobertura e o loot inclui rifle, munição e suprimentos. O setor **Terminal** tem equipamento adicional e o abrigo de extração.

As passagens norte e sul ligam os três setores. Painéis azuis fecham o centro das divisórias. Quatro acertos concentrados abrem uma linha de visão e de tiro, mantendo a passagem do personagem pelas laterais.

A configuração muda em ordem entre **Pórtico Central**, **Corredor Sul** e **Corredor Norte**. A posição da carga, a distribuição de parte do loot e as patrulhas acompanham a configuração. O HUD informa a posição da carga. Todos os clientes recebem a mesma configuração e a sequência continua após reiniciar o servidor.

- **A | Pátio** fica na passagem sul da Triagem, a cerca de 46 m do Hangar. Entre por inteiro na área marcada e aguarde **três segundos**. O Pátio fica exposto ao corredor de carga.
- **B | Abrigo** fica no norte do Terminal, a cerca de 93 m do Hangar. Mire no painel próximo à entrada e pressione **E** para liberar a extração para a rodada. Entre na marcação sob a cobertura e aguarde **oito segundos**.

Sair da área cancela a contagem. Voltar inicia uma contagem completa. O HUD mostra o estado das duas rotas e o tempo individual de quem está extraindo.

O módulo da carga selada desbloqueia a fabricação de munição na bancada. Veja [carga selada, bots e bancada](carga-bots-bancada.md).

## Jogar localmente

Abra `Testar-Marau6-DoisClientes.cmd` com o Docker Desktop em execução. O teste usa perfis e itens isolados. Na Unreal, abra `Content/Marau6/Arena/Lvl_Terminal.umap` e use **Play As Client** com um ou dois jogadores depois de iniciar o backend local.

O mapa `Lvl_FirstPerson` continua disponível para as regressões do protótipo. A arena nova tem geometria, luzes, loot, zonas de extração e pontos de navegação editáveis diretamente no editor.

## Verificar as partidas

Com o PostgreSQL do Marau6 em execução, rode os testes locais abaixo. Cada teste usa seu próprio esquema no banco.

```powershell
./scripts/Test-Marau6Integration.ps1 -EditorExe E:/UE584/Engine/Binaries/Win64/UnrealEditor-Cmd.exe -PIE -ArenaSolo -Render
./scripts/Test-Marau6Integration.ps1 -EditorExe E:/UE584/Engine/Binaries/Win64/UnrealEditor-Cmd.exe -PIE -ArenaDuo -Render
./scripts/Test-Marau6Integration.ps1 -EditorExe E:/UE584/Engine/Binaries/Win64/UnrealEditor-Cmd.exe -PIE -RotationSolo -Render
./scripts/Test-Marau6Integration.ps1 -EditorExe E:/UE584/Engine/Binaries/Win64/UnrealEditor-Cmd.exe -PIE -RotationDuo -Render
./scripts/Test-Marau6Backend.ps1 -TerminalRotation
```

Os testes de percurso atravessam a arena a pé. Os testes de rotação verificam as três configurações, a fabricação e uso da munição, a ativação do Abrigo, os cancelamentos e a desconexão durante a contagem. Os registros e capturas ficam em `LocalSettings`.
