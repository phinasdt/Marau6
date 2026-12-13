# Carga selada, bots e bancada

## Carga selada da Triagem

O contêiner alterna entre o Pórtico Central, o Corredor Sul e o Corredor Norte da Triagem. Confira o local indicado no HUD. Aproxime-se, mire no contêiner e pressione **E**. Mantenha a mira e fique ao alcance por quatro segundos. Afastar-se, desviar a mira ou sofrer dano cancela a abertura e libera a carga para outro jogador. A mochila precisa ter espaço.

O primeiro jogador que conclui recebe um **Módulo de navegação** na mochila. Há um módulo por rodada. Ele pode ser descartado ou perdido na morte e ocupa um slot comum, fora do safe pocket. Ao extrair, o servidor prioriza uma vaga na stash e pode usar o slot original se a stash estiver cheia e o slot ainda estiver livre. O relatório mostra a destinação confirmada. A próxima rodada sela uma nova carga.

## Disparos e cobertura

Bots investigam o ponto de um disparo do jogador que o servidor confirmou. O alcance de audição vai até cerca de 23 m em espaço aberto e cai pela metade quando há um obstáculo no caminho. A visão tem prioridade sobre o som. Se perderem o contato visual, os bots procuram cobertura navegável em relação ao último ponto visto. Depois, investigam a região ou voltam à patrulha.

Um painel intacto corta a linha de visão. Uma abertura pode restabelecer a visão quando a trajetória entre o bot e o jogador atravessa o buraco.

## Bancada

Na base, mova **duas peças para a stash** e clique em **Kit médico · 2 peças**. A receita coloca um suprimento no primeiro slot liberado pelas peças.

Com um módulo de navegação na stash, clique em **Liberar munição · 1 módulo**. Isso consome o módulo e desbloqueia a receita permanentemente para o perfil. **Munição · 2 peças** fabrica uma caixa de 20 cartuchos na stash. No kit personalizado, mova a caixa para a mochila ou para o safe pocket para levá-la. Arraste a caixa sobre o rifle para transferir os cartuchos à reserva quando os 20 couberem.

O relatório da última incursão aparece na base. Ele lista por tipo o que foi para a stash, o que voltou ao equipamento e o que foi perdido. É salvo quando o servidor confirma o resultado.

## Testes locais

Com o PostgreSQL local do Marau6 em execução, rode os cenários isolados.

```powershell
./scripts/Test-Marau6Backend.ps1
./scripts/Test-Marau6Integration.ps1 -EditorExe E:/UE584/Engine/Binaries/Win64/UnrealEditor-Cmd.exe -PIE -ProgressionSolo -Render
./scripts/Test-Marau6Integration.ps1 -EditorExe E:/UE584/Engine/Binaries/Win64/UnrealEditor-Cmd.exe -PIE -ProgressionDuo -Render
```
