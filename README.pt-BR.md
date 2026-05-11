# RUAWDS

RUAWDS significa `Realtek USB Audio` + `Windows Driver Sucks`.

O objetivo do projeto é automatizar o workaround manual usado quando alguns dispositivos `Realtek USB Audio` param de reproduzir áudio no Windows. Em vez de abrir o Device Manager e desativar/reativar o dispositivo manualmente, o `ruawds.exe` faz isso pela API do Windows.

## Status

Esta primeira versão foi pensada para uso manual:

- listar os dispositivos de áudio compatíveis encontrados;
- desativar e reativar automaticamente os dispositivos `Realtek USB Audio` encontrados;
- permitir filtrar por nome ou `instance ID` para mirar um único dispositivo.

O foco inicial é Windows 10 e Windows 11.

## Como funciona

O programa enumera dispositivos presentes na classe `MEDIA` (`Sound, video and game controllers`) usando `SetupAPI`, procura entradas que pareçam ser `Realtek USB Audio` e, ao executar `fix`, faz:

1. `disable`
2. espera alguns milissegundos
3. `enable`

Por padrão, se vários dispositivos compatíveis forem encontrados, todos eles serão processados.

Se o dispositivo alvo estiver em uso como saída padrão de áudio, o RUAWDS tenta mover temporariamente o endpoint padrão para outra saída de renderização ativa, executar o reset e depois restaurar a configuração original. Se isso não for possível, o programa informa a falha e pode ser necessário trocar a saída manualmente antes de executar `fix`.

## Requisitos

- Windows 10 ou Windows 11
- PowerShell para o script de setup do toolchain
- Permissões de administrador para usar `ruawds fix`
- Microsoft Visual C++ Build Tools 2022 com Windows SDK

## Instalando o compilador e ferramentas

O script abaixo baixa o bootstrapper oficial da Microsoft e instala o workload de C++ com Windows SDK:

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\install_msvc_build_tools.ps1
```

Observações:

- execute o PowerShell como administrador;
- o script instala o Build Tools em `C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools` por padrão;
- se quiser reutilizar um bootstrapper já baixado em `%TEMP%\vs_BuildTools.exe`, use `-SkipDownload`.

## Compilando

Abra um Developer Command Prompt do Visual Studio, entre na pasta do projeto e rode:

```bat
nmake /f Makefile
```

O executável será gerado em `build\ruawds.exe`.

Para limpar os artefatos:

```bat
nmake /f Makefile clean
```

## Uso

Mostrar ajuda:

```bat
build\ruawds.exe --help
```

Listar dispositivos compatíveis:

```bat
build\ruawds.exe list
```

Listar apenas dispositivos cujo nome contenha um texto:

```bat
build\ruawds.exe list --name "Digital Output"
```

Executar o workaround em todos os dispositivos compatíveis encontrados:

```bat
build\ruawds.exe fix
```

Executar o workaround em um único dispositivo pelo nome:

```bat
build\ruawds.exe fix --name "Realtek Digital Output"
```

Executar o workaround em um único dispositivo pelo `instance ID`:

```bat
build\ruawds.exe fix --instance-id "USB\VID_0BDA&PID_XXXX\..."
```

Alterar o tempo de espera entre desativar e reativar:

```bat
build\ruawds.exe fix --delay-ms 3000
```

## Códigos de saída

- `0`: sucesso
- `1`: argumentos inválidos
- `2`: nenhum dispositivo compatível encontrado
- `3`: privilégios elevados necessários
- `4`: falha ao enumerar ou alterar o estado do dispositivo

## Como o dispositivo é identificado

O match é heurístico. A ferramenta procura dispositivos presentes cuja combinação de propriedades indique `Realtek` e `USB Audio`, priorizando:

- `Friendly Name`
- `Device Description`
- `Manufacturer`
- `Hardware IDs`

Se o match automático não for suficiente, use `--name` ou `--instance-id`.

## Limitações conhecidas

- ainda não existe detecção automática do problema;
- ainda não existe serviço em background, app de bandeja ou tarefa agendada;
- o comportamento foi planejado para dispositivos `Realtek USB Audio`, mas precisa de validação em mais hardwares;
- a troca temporária da saída padrão usa uma API privada do Windows e pode variar entre versões do sistema;
- alterar o estado do dispositivo exige permissão administrativa.

## Estrutura do projeto

- `src/main.cpp`: CLI principal e integração com SetupAPI
- `scripts/install_msvc_build_tools.ps1`: bootstrap do ambiente MSVC
- `Makefile`: build com `nmake`

## Autoria

O código deste projeto foi escrito pelo [OpenAI Codex](https://openai.com/codex/). Mantenedores humanos revisam as mudanças, executam os builds e cuidam da documentação.

## Contribuindo

Issues e pull requests são bem-vindos. Se você conseguir reproduzir o problema em outro hardware Realtek USB Audio, compartilhar o modelo da placa-mãe, codec, saída usada e versão do Windows ajuda bastante.