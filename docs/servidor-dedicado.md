# Servidor dedicado e clientes Windows

Os executáveis funcionam fora do editor da Unreal. Conexão de dois clientes, desconexão/reconexão na base e recuperação do servidor/backend foram verificadas. A validação manual de combate, loot, cura, extração e destruição nos clientes empacotados permanece pendente.

## Testar sem usar sua stash principal

1. Mantenha o Docker Desktop aberto.
2. Execute `Testar-Marau6-DoisClientes.cmd` na raiz do projeto.
3. Aguarde o servidor ficar pronto e as duas janelas abrirem. Cada janela recebe um perfil de desenvolvimento diferente.
4. Use **ENTRAR** em cada janela. O kit básico é o padrão; os perfis e itens dessa execução são de teste.
5. Ao terminar, feche as duas janelas do jogo. O teste encerra automaticamente seu servidor e backend e libera as portas para outra execução. Também é possível interromper pelo console com Ctrl+C. O teste controla apenas os processos desta execução.

Cada execução cria um esquema PostgreSQL e um diretório próprios em `LocalSettings/StandaloneTests/<GUID>`. Itens desses testes não entram na stash principal. Os registros permanecem disponíveis para diagnóstico.

Controles: WASD para andar; mouse para olhar; clique esquerdo para disparar; R para recarregar; TAB para inventário; E para coletar; H para usar o suprimento selecionado. No inventário, arraste os itens com o mouse. A zona verde permite extração após a contagem; quatro tiros próximos em uma parede azul abrem um buraco por onde passam os disparos seguintes.

## Uso com os perfis principais

- `Iniciar-Servidor-Marau6.cmd`: prepara o PostgreSQL/backend do Marau6 e inicia o servidor.
- `Iniciar-Cliente-Marau6.cmd`: abre uma janela do jogo; execute duas vezes para dois clientes.
- `Parar-Servidor-Marau6.cmd`: encerra somente o servidor registrado deste projeto e preserva seu diário.

Feche a Unreal antes de iniciar os perfis principais; não use o editor e o servidor dedicado ao mesmo tempo com esses perfis. Na primeira execução, se existir Saved/Persistence/current.json e ainda não houver diário dedicado, o iniciador valida e copia o diário antigo, incluindo comandos pendentes, para LocalSettings/DedicatedRuntime/Persistence/current.json. O original e uma cópia legacy-editor-backup.json são preservados. Um diário dedicado existente nunca é substituído. Diário inválido ou editor/servidor aberto bloqueia a preparação, sem encerrar processos nem alterar a stash. A recuperação das operações é feita pelo servidor e backend existentes. Feche os clientes antes de parar o servidor. Uma partida interrompida segue a recuperação e a regra atual de abandono; isso não equivale a extrair. O kit básico permite testar sem levar o equipamento personalizado do perfil.

O modo normal usa API `127.0.0.1:5186` e jogo `127.0.0.1:7777`. Testes usam API `5187` e jogo `7787`. O servidor está limitado a loopback; este bloco não publica partidas na internet nem implementa contas de produção.

## Persistência e arquivos privados

A stash continua no PostgreSQL. O servidor mantém configuração e diário em `LocalSettings/DedicatedRuntime`, fora dos pacotes. Logs, configurações da engine e relatórios de falha também usam diretórios externos via `-UserDir`; cada cliente tem seu próprio diretório.

O cliente não recebe senha do banco ou chave da API no pacote, nos argumentos ou nas variáveis de ambiente específicas do Marau6. O servidor recebe apenas sua configuração privada de API; a senha do banco pertence ao backend.

Não distribua a pasta `LocalSettings` inteira. A distribuição do cliente fica em `LocalSettings/Packaged/WindowsClient`. O pacote do servidor fica em `LocalSettings/Packaged/WindowsServer`; arquivos privados de execução ficam separados.

Nesta máquina, o PostgreSQL passou a usar a porta local **15436**, pois o Windows reservou a faixa que continha 55436. O volume `marau6_marau6_data` foi preservado. A configuração `dbPort` em `LocalSettings/marau6.json` controla a porta; o padrão para configurações antigas continua sendo 55436. Nenhuma reserva global de portas, firewall ou serviço de outro projeto foi alterado.

## Compilar e empacotar

Engine fonte: `E:\UE584`, um junction para `E:\VisualStudio\Marau6\LocalSettings\UE584`. O atalho evita que a ferramenta classifique módulos da engine como parte do jogo; não duplica os arquivos. A instalação do Launcher foi preservada.

Versão oficial: tag `5.8.4-release`, objeto anotado `82f8143183f2244176f775ad5a13e8a0224c8f81`, commit `f45729c0b6f097038e72b52d366a62baeca3275b`. Compilação com Visual Studio 2026/MSVC 14.51.36260. O código da engine não é enviado ao repositório do jogo.

O MSVC instalado removeu o cabeçalho antigo `hash_map`. O ajuste local em `nvtess.h` mantém `hash_map` apenas no ramo que depende desse cabeçalho. O ramo `NO_STL` inclui `functional` e `vector` explicitamente. A engine compilou após esse ajuste. Ferramentas de empacotamento exigiram também recursos de iOS do conjunto comum de AutomationTool, mesmo com alvo Windows.

Execute um alvo por vez:

```powershell
./scripts/Build-Marau6Standalone.ps1 -Target Server
./scripts/Build-Marau6Standalone.ps1 -Target Client
```

Use `-SkipBuild` apenas quando o executável correspondente já estiver atualizado. O script exige UnrealPak e ShaderCompileWorker, limita o paralelismo e verifica o pacote resultante. A compilação nativa não gera informação completa de depuração; o servidor conserva símbolos públicos de ligação para diagnóstico. O cliente omite também esses símbolos. Os arquivos da engine e os intermediários ocupam muito mais espaço que os pacotes finais.

Não apague intermediários para tentar acelerar uma retomada: isso pode exigir recompilação. A remoção futura da engine precisa considerar onde serão geradas as próximas versões.

## Verificações executadas

- 45 testes Unreal aprovados, incluindo caminhos externos e loot sem componentes visuais.
- 37 contratos de backend e verificações após reinício aprovados.
- Testes dos iniciadores: cópia e backup do diário antigo, preservação de comandos pendentes, rejeição de diário inválido e de editor/servidor ativo, sem substituir diário dedicado existente.
- Servidor e dois clientes empacotados conectados sem UnrealEditor, tanto em execução sem renderização quanto na inicialização gráfica.
- Desconexão e reconexão de cliente na base.
- Encerramento abrupto e reinício do servidor e backend: diário recuperado, partida anterior fechada e itens da base preservados sem duplicação.
- Dois clientes conectados novamente após a recuperação.
- Cancelamento do pipeline PowerShell em KeepRunning: o finally encerrou os dois clientes, servidor e backend da execução. Ctrl+C em console interativo permanece para confirmação manual.
- Estado principal PostgreSQL comparado antes/depois dos testes isolados e preservado.

```powershell
./scripts/Test-Marau6Standalone.ps1 -Lifecycle
```

O teste acima não afirma validar combate ou abandono durante uma partida com equipamento carregado. Esses cenários, e a interação visual, devem ser confirmados antes de considerar o bloco integralmente validado. O controle automatizado de janelas não respondeu nesta sessão; a validação visual/manual está pendente.

## Correção específica para servidor empacotado

O cook remove componentes puramente visuais de loot colocado no mapa. A atualização de texto e malha passou a tolerar esses componentes ausentes, preservando identidade, colisão e coleta autoritativa. A falha original foi reproduzida em teste antes da correção; a suíte completa passou depois.

Os resultados e logs detalhados estão em `LocalSettings`. Nenhum PR ou merge deste bloco foi publicado; primeiro deve ocorrer a validação manual.

## Retorno à base e rodada com um participante

O primeiro teste na AWS confirmou que a extração e os itens estavam salvos, mas a prévia do kit básico ocultava o equipamento real e a próxima rodada exigia dois resultados mesmo com um único participante. A correção permite nova rodada depois que todos os perfis que efetivamente entraram terminarem, mantendo o bloqueio enquanto houver participante ativo, entrada ou confirmação pendente.

A confirmação de extração passa a mostrar o equipamento salvo. Ao carregar um perfil com revisão maior que zero, inclusive após reiniciar o servidor, a base apresenta o equipamento real; ainda é possível escolher explicitamente o kit básico. Perfis novos mantêm a prévia básica inicial. Após resultado confirmado, troca de kit e perfil fica disponível; cada perfil continua limitado a uma entrada por rodada.

Essa atualização não requer migrar ou apagar o banco, alterar o diário, substituir a chave da API ou baixar outro cliente. O executável de correção para o mesmo pacote de assets fica em `LocalSettings/CloudDeploy/ServerHotfix/Marau6Server.exe`; pare somente o processo do jogo antes de substituir o arquivo correspondente no pacote remoto. Mantenha o backend aberto. A validação manual na AWS deve ocorrer depois da substituição e reinicialização.
