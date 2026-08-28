# ARGUS — nó do trator

Duas placas, um código: **Heltec WiFi LoRa 32 V3** (ESP32-S3, GNSS externo) e
**LILYGO T-Beam V1.2** (ESP32, GNSS embarcado). O nó lê o GNSS, sobe um Access
Point Wi-Fi próprio,
serve a tela da cabine com a posição ao vivo e **acumula as leituras num buffer
local**, que é descarregado para a `argus-webapi` quando aparece uma rede
conhecida.

Os nós **transmitem a própria posição por LoRa a 1 Hz** e plotam os vizinhos no
radar. **Ainda sem detecção de convergência** — todo contato entra como `ok`; o
alerta por CPA/TCPA é a próxima etapa.

A placa não depende de nada externo para funcionar: sem rede, ela bufferiza;
sem fix, ela diz que está sem fix; sem vizinho no ar, o radar diz `SEM CONTATO`.

O escopo final do produto e o caminho até lá estão em [SCOPE.md](SCOPE.md).

---

## Build e gravação (Windows nativo, VS Code + PlatformIO)

Dois envs. O default é o Heltec; para o T-Beam, acrescente `-e t-beam`.

| env | Placa | Porta | USB |
|---|---|---|---|
| `heltec-v3` (default) | Heltec WiFi LoRa 32 V3 | COM3 | CP2102 |
| `t-beam` | LILYGO T-Beam V1.2 | COM4 | CH9102 |

São **dois** uploads. Esquecer o segundo é o erro mais comum: o AP sobe, o
navegador conecta e a página responde 404.

```bash
pio run -t upload
```

```bash
pio run -t uploadfs
```

Para o T-Beam:

```bash
pio run -e t-beam -t upload -t uploadfs
```

- `upload` grava **só o firmware** (`src/` + `include/`).
- `uploadfs` grava **só o filesystem** (a pasta `data/`, que contém a página).

Você só precisa repetir `uploadfs` quando mexer em `data/index.html`.
Se esquecer, o firmware detecta e serve uma página de socorro dizendo
exatamente isso — mas o log serial já avisa antes:

```
[FS] !! index.html ausente no LittleFS.
[FS]    Rode: pio run -t uploadfs   (upload NAO envia data/)
```

Monitor serial:

```bash
pio device monitor
```

As portas estão fixadas no `platformio.ini`. Se mudarem de USB, ajuste
`upload_port` e `monitor_port` do env correspondente — `pio device list` mostra
qual é qual pelo chip (CP2102 = Heltec, CH9102 = T-Beam).

---

## Conectar

| | |
|---|---|
| SSID | `trator-01` |
| Senha | `trator1234` |
| URL | `http://192.168.4.1` |

O celular vai reclamar que "a rede não tem internet" e pode tentar sair dela
sozinho — é esperado, o AP é isolado por definição. No Android, escolha
*manter conexão* quando aparecer o aviso.

---

## Diagnóstico de GNSS — como ler o serial

O log sai a cada **2 s** (não a cada loop, senão inunda o terminal).

Sem fix:

```
[GNSS] SEM FIX  chars=2417 cks_err=0 sent_ok=71 | em_uso=0 em_vista=9 snr_max=32 qual=0 | t=34s
```

### `em_uso` vs `em_vista` — a distinção que resolve o "sats=0 pra sempre"

`gps.satellites.value()` do TinyGPSPlus lê o campo 7 do `$GPGGA`, que conta
satélites **usados na solução**. Sem fix esse número é **0 por definição**,
mesmo com o receptor rastreando meio céu. Ficar olhando para ele enquanto se
espera o fix não diz nada.

Quem informa é o `$GPGSV`, e o firmware faz esse parsing:

| campo | origem | o que significa |
|---|---|---|
| `em_uso` | GGA campo 7 | satélites na solução. Só sobe **depois** do fix. |
| `em_vista` | GSV campo 3 | satélites que o receptor enxerga. **Sobe antes do fix.** |
| `snr_max` | GSV, dB-Hz | melhor sinal na janela de 2 s. Acima de ~30 é bom; 0 é antena surda. |
| `qual` | GGA campo 6 | 0 = sem fix, 1 = GPS, 2 = DGPS. |

Regra prática: `em_vista` subindo com `snr_max` acima de 25 significa que o
hardware está inteiro e é só questão de esperar. `em_vista=0` por mais de um
minuto com NMEA chegando limpo é problema de **RF**, não de UART.

Com fix:

```
[GNSS] FIX  lat=-23.5612345 lon=-46.6567890  vel=0.00km/h  cog=132.4(congelado)
       em_uso=8 hdop=1.20 alt=745.3m  utc=2026-08-25T14:03:22Z  age=380ms
```

### Tabela de decisão

| Sintoma | Significado | O que fazer |
|---|---|---|
| `chars` subindo, `em_vista > 0`, `snr_max > 25` | UART boa, antena boa, está rastreando. É só busca. | Espere. Precisa de 4 satélites para solução 3D. Fix frio a céu aberto leva até 5 min — o NEO-6M baixa o almanaque a 50 bit/s. |
| `chars` subindo, `em_vista = 0` por mais de 1 min | NMEA chega limpo, mas o receptor não enxerga nada. Problema de **RF**. | Antena. Ver abaixo. **GPS não pega em ambiente interno** — nem perto da janela, na maioria dos casos. |
| `em_vista > 0` mas `snr_max = 0` | Satélites listados sem sinal aproveitável. | Antena mal encaixada ou danificada. |
| `chars = 0` | **Nada chega na UART.** | 1) RX/TX invertidos → `include/pins.h`. 2) Rail do GNSS desligado → confira o bloco `[PMU]` no boot. |
| `cks_err` alto (comparável a `sent_ok`) | Baud errado, ou solda/cabo ruim. | Teste `GPS_BAUD = 115200` em `include/config.h`. |
| `chars` sobe mas `sent_ok = 0` | Chega byte, mas nenhuma sentença NMEA fecha. Baud errado. | Mesma coisa: teste 115200. |

O firmware já imprime essas conclusões sozinho quando detecta o padrão — a
tabela acima é só para você conferir o raciocínio.

### Quando o problema é de antena

O T-Beam tem **dois conectores u.FL**: um do SX1276 (LoRa) e um do NEO-6M
(GPS). Trocar os dois é o erro clássico e não gera erro nenhum: o GPS liga,
fala NMEA normalmente e nunca vê satélite. Confira que a antena cerâmica
quadrada está no conector ao lado do módulo GNSS.

**O teste mais rápido é trocar a antena por outra e ver se o fix volta.** Já
aconteceu neste projeto: uma antena defeituosa produz exatamente zero sinais de
erro — NMEA chega limpo, checksum bate, o módulo responde normalmente, e
`em_vista` fica em 0 para sempre. Nenhum contador do firmware distingue "antena
ruim" de "céu bloqueado"; só a troca distingue.

Uma antena de GPS ruim costuma ser: cabo u.FL rompido por dentro (o coaxial
quebra perto do conector depois de algumas dobras), antena **passiva** onde se
espera uma **ativa** (a do T-Beam tem LNA alimentado pelo próprio NEO-6M), ou
antena de outra banda — GPS é 1575,42 MHz, LoRa é 915 MHz, e as duas encaixam
no mesmo conector sem reclamar.

Outros pontos, em ordem de frequência:

- **Ambiente interno.** Sinal de GPS chega em torno de −130 dBm; laje e telhado
  matam. Teste a céu aberto, com a antena para cima e sem obstrução.
- **u.FL mal encaixado.** Ele encaixa com um clique seco. Meio encaixado dá
  contato intermitente e SNR baixo.
- **Bateria de backup do módulo descarregada.** Sem ela, todo boot é *cold
  start* (~5 min em vez de segundos). Não impede o fix, só atrasa.

Que outro NEO-6M já tenha funcionado nesse mesmo lugar não descarta nada
disso: o que muda entre os dois é justamente a antena e o cabo.

### O bloco `[PWR]` no boot — a mesma armadilha nas duas placas

Nas duas placas existe um caminho de energia que, se ficar desligado, deixa o
GPS **mudo para sempre**: a placa acende, o serial funciona, e parece defeito de
fábrica. O mecanismo é diferente, o sintoma é idêntico.

**T-Beam** — o NEO-6M vive num rail do AXP2101:

```
[I2C]   0x34
[PWR] AXP2101 ok - DC1 + ALDO1..ALDO4 em 3300 mV
```

Se aparecer `[PWR] AXP2101 ausente`, o barramento não achou nada em `0x34`. Há
lotes da placa sem AXP2101 e o mesmo binário roda nos dois casos — a detecção é
por scan I²C em runtime, não por flag. Se a sua placa tem PMU e mesmo assim não
aparece, o problema é o I²C (`SDA=21`, `SCL=22`).

**Heltec V3** — não há PMU, mas há o trilho **Vext** (3,3 V comutado, GPIO 36,
**ativo em LOW**). O firmware liga sempre:

```
[PWR] Heltec V3: trilho Vext ligado (sem PMU nesta placa)
```

Assim o GNSS funciona tanto ligado no `3V3` fixo quanto no `Vext`, sem depender
de como o cabo foi soldado.

---

## Brownout no boot

Sintoma: o log vai até `[SYS] subindo Wi-Fi (pico de corrente)` e a placa
reseta com

```
Brownout detector was triggered
```

Não é bug de lógica — é elétrico. O rádio Wi-Fi puxa picos de ~300 mA ao
iniciar e a tensão afunda abaixo do limiar do detector do ESP32 (~2,7 V).

O firmware já aplica as três mitigações, em `board.cpp` e `webui.cpp`:

1. **Limite de corrente de entrada do AXP2101 em 2000 mA.** O default de
   fábrica é 500 mA — o pico do rádio simplesmente não cabe.
2. **Corrente de carga da bateria em 300 mA** (`PMU_CHARGE_CURRENT`). Com a
   carga em corrente alta, a bateria compete com o rádio pela corrente da
   porta USB e ganha.
3. **TX do Wi-Fi em 15 dBm** (`AP_TX_POWER`) em vez dos 19,5 dBm default.
   Corta o pico e ainda cobre a cabine inteira.

Se ainda assim resetar, na ordem:

- **Coloque uma 18650 carregada.** O T-Beam foi projetado para a bateria
  bancar os picos; a porta USB sozinha é o caso ruim. O boot agora informa
  `(bateria presente)` ou `(sem bateria)`.
- Troque o cabo USB — cabo fino de carga tem resistência alta o bastante para
  causar isso sozinho.
- Use uma porta USB traseira do PC ou uma fonte de 2 A, não hub passivo.
- Baixe `AP_TX_POWER` para `WIFI_POWER_11dBm` em `include/config.h`.

Desligar o detector de brownout por software "resolve" o log e troca o reset
limpo por corrupção silenciosa de flash. Não faça isso.

---

## Pinos e ligação do GNSS

Tudo em [include/pins.h](include/pins.h), num bloco por placa. Qual bloco vale é
decidido pelo env, não por edição no arquivo.

### Heltec V3 — NEO-6M externo

| NEO-6M | Heltec V3 | Observação |
|---|---|---|
| `VCC` | **3V3** | **Não use 5V.** O ESP32-S3 não é tolerante a 5 V, e um módulo que alimente o TX em 5 V queima o pino. |
| `GND` | `GND` | |
| `TX` | `GPIO 47` | é o `PIN_GPS_RX`: o ESP32 **recebe** aqui |
| `RX` | `GPIO 48` | `PIN_GPS_TX`; só serve para configurar o módulo, pode ficar solto |
| `PPS` | — | não usado |

No ESP32-S3 qualquer GPIO serve para UART (matriz de GPIO), então 47/48 foram
escolhidos só por estarem livres. **Se não estiverem no silk da sua placa**,
troque por `6` e `7` em `pins.h` — é uma linha e um reflash.

Pinos que **não** dá para usar no V3, e por quê:

| GPIO | Ocupado por |
|---|---|
| 8–14 | rádio SX1262 |
| 17, 18, 21 | OLED (SDA, SCL, RST) |
| 19, 20 | USB |
| 43, 44 | console serial (UART0) |
| 35, 36, 37 | LED, Vext, controle do ADC de bateria |
| 0, 45, 46 | botão e pinos de strapping (boot) |

### T-Beam V1.2 — NEO-6M embarcado

| Sinal | GPIO | Observação |
|---|---|---|
| `PIN_GPS_RX` | 34 | ESP32 **recebe** o TX do GPS. GPIO 34–39 são *input-only* — servem para RX e nunca para TX. |
| `PIN_GPS_TX` | 12 | ESP32 transmite para o RX do GPS. |
| `I2C_SDA` / `I2C_SCL` | 21 / 22 | PMU. |
| `PIN_LED` | 4 | Aceso = com fix. Piscando = sem fix. |

Se `chars` ficar em 0, o teste rápido é `PIN_GPS_RX = 12` e `PIN_GPS_TX = -1`:
o NEO-6M só precisa da linha TX→RX para cuspir NMEA.

A UART é `HardwareSerial` (UART1), **não** `SoftwareSerial`: NMEA a 9600 com
SoftwareSerial perde caractere quando o Wi-Fi mexe no scheduler, e o parsing
quebra de forma intermitente.

---

## A página

Arquivo único, `data/index.html`: HTML/CSS/JS puro, sem framework e sem CDN —
não há internet nesse AP e o flash é pouco.

O estado é empurrado por **SSE** (`EventSource`) a 1 Hz, mesma taxa do NEO-6M.
SSE e não WebSocket porque o fluxo é unidirecional servidor→navegador e o SSE
reconecta sozinho, sem código de retry.

**A tela existe para responder uma pergunta: "de que lado ele vem?"** Por isso o
radar ocupa o espaço nobre mesmo vazio — é o elemento que decide se o sistema
serve ou não. Posição própria, velocidade e diagnóstico são contexto e ficam
embaixo.

Hierarquia: **radar → estado do fix → posição e vetor → diagnóstico**.

O desenho segue o contexto de uso — sol a pino, 85–100 dB, luva grossa, trator
sacudindo. O operador não lê a tela, confere a tela de relance:

- fundo quase preto com elementos quase brancos; nada de cinza médio, que
  desaparece no reflexo;
- estado nunca codificado só por cor: **sem fix** tem cor, texto *e* hachura
  diagonal; cada contato tem cor, número e palavra;
- sem fix, as coordenadas viram `--.-------`. Nunca zeros disfarçados de dado;
- a qualidade do sinal está fundida no indicador de fix (`FIX BOM` / `FIX FRACO`,
  a partir do HDOP) em vez de ocupar um número separado;
- sats/HDOP/altitude/UTC ficam numa linha discreta no rodapé: são dados de
  manutenção, não de operação;
- indicador de conexão que mostra há quantos segundos o último pacote chegou,
  para separar "a placa travou" de "a página desconectou";
- **nenhum elemento interativo**. É display puro — não há nada para acertar de
  luva num trator sacudindo.

### O radar

Você no centro, contatos em volta, anéis de distância. O anel externo se ajusta
ao contato mais distante, **limitado a 1 km**: acima disso não existe risco de
colisão, e deixar um contato irrelevante a 3 km definir a escala empurra a
ameaça de 142 m para cima do centro, invisível. Quem estiver além do anel é
desenhado na borda, tracejado, com a distância exata na linha ao lado.

Cada contato tem uma marca numerada no radar e uma linha correspondente na
lista: `1 · ESQUERDA · 142 m · TRATOR-02 · ALERTA · CPA 38s`. **Scroll não se
usa em cabine que sacode**, então a lista nunca rola — a página mede a altura
disponível e corta o que não cabe. O contato sai da *lista*, nunca do *radar*:
a marca numerada continua lá.

#### O referencial é dado, não suposição

Para dizer "esquerda" é preciso saber para onde **você** aponta. O GNSS dá COG,
a direção do *movimento*, que nem sempre é a direção da máquina. A tela declara
em qual referencial está, sempre visível ao lado do título:

| Selo | Quando | O que promete |
|---|---|---|
| `PROA` | andando acima do limiar | lado relativo confiável; sua seta aponta para cima |
| `PROA TRAVADA` | parado, com rumo anterior | lado relativo estimado; selo tracejado âmbar |
| `NORTE` | nunca houve rumo | **não promete lado**: vira norte-acima e sua marca deixa de ser seta, vira círculo tracejado |

Fingir que sabe o lado sem saber a proa seria a única mentira perigosa que essa
tela poderia contar — mandaria o operador olhar para o lado oposto ao perigo.
O raciocínio completo e o caminho do giroscópio estão no [SCOPE.md](SCOPE.md).

### Contrato com o firmware (Fase 2)

Hoje **o firmware não manda o campo `peers`** — não há rádio, e o radar mostra
`SEM CONTATO`, que é verdade e não lacuna. Na Fase 2 basta incluir no JSON do
SSE:

```js
peers: [{
  id:    "trator-02",   // identificador do nó
  dist:  142,           // metros até ele
  brg:   37,            // rumo ABSOLUTO para ele, graus (0 = norte)
  state: "ok" | "atencao" | "alerta" | "perdido",   // saída da detecção CPA/TCPA
  tcpa:  38             // segundos até a aproximação máxima (opcional)
}]
```

O `brg` é absoluto; a conversão para lado relativo é feita na página, a partir
do referencial vigente. A lista ordena por perigo (alerta, atenção, ok,
perdido) e depois por proximidade.

### Retrato e paisagem são layouts diferentes, não o mesmo espremido

Em pé sobra altura e os blocos empilham. **Deitado sobra largura e falta
altura**: num celular em paisagem restam ~280–340 px de altura útil depois da
barra do navegador, e empilhar ali estoura a tela. Por isso a paisagem põe os
painéis lado a lado, e todos os tamanhos passam a ter o `vh` como teto —
escalar só pela largura foi exatamente o que quebrou o layout na primeira
versão.

O radar é sempre quadrado: em pé o painel abraça o quadrado e a sobra vai para
a lista e os dados; deitado ele se ajusta à altura e centraliza.

Testado sem quebra em 375×812 e 360×640 (retrato) e 812×375, 740×320, 640×300 e
800×280 (paisagem), com e sem contatos no radar.

---

## Rádio LoRa — broadcast de posição

Cada nó grita a própria posição a 1 Hz e escuta a dos outros. **Broadcast puro:
sem destino, sem ACK, sem retransmissão.** Se um pacote se perde, o próximo vem
em 1 segundo — retransmitir posição velha seria pior que perder.

O pacote tem **20 bytes**, binário:

| campo | bytes | |
|---|---|---|
| `magic` + `version` | 2 | descarta lixo de outra rede e firmware de outra versão |
| `node` | 1 | número do trator |
| `flags` | 1 | bit 0: rumo é medição viva |
| `ts` | 4 | epoch UTC do GNSS |
| `lat1e7` / `lon1e7` | 8 | graus × 1e7, inteiros |
| `speedCms` | 2 | cm/s |
| `courseDdeg` | 2 | decigraus |

Inteiro em tudo, de propósito: float na rede é uma forma de dois nós discordarem
sobre o mesmo número.

### `lora_params.h` — o arquivo mais perigoso do projeto

Frequência, SF, largura de banda, coding rate e sync word ficam **num header
único que todos os nós incluem**. Se dois nós divergirem em um só desses
valores, o resultado não é erro nem log: é **silêncio absoluto**. Os dois
transmitem felizes, os dois escutam, e nenhum ouve nada — idêntico a rádio
queimado.

Parâmetros atuais: **923,0 MHz · SF9 · BW 125 kHz · CR 4/5 · sync 0x12 · 17 dBm**,
o que dá ~82 ms de tempo no ar por pacote.

A frequência foi escolhida pelo hardware **mais restrito**: o módulo do T-Beam é
de 923 MHz, e o Heltec (863–928) cobre isso de sobra. Está dentro da faixa ISM
de 915–928 MHz liberada no Brasil.

⚠️ Trocar de banda só vale se as duas placas aceitarem — um rádio de 868
transmitindo em 915 tem filtro e casamento de antena errados, e o alcance
despenca sem dar erro nenhum. E mudou aqui, **regrave todos os nós juntos**.

### Colisão

Dois nós que subirem no mesmo instante colidiriam a cada segundo, para sempre,
com período fixo. Cada transmissão soma um jitter aleatório de até 250 ms, o que
quebra o passo. O upgrade natural é fatiar o segundo em slots por nó usando a
hora do GNSS (que já é comum a todos), mas isso exige o **PPS** ligado: sem ele
o erro de fase chega a centenas de milissegundos e o slot não fecha.

### Como saber se está funcionando

O radar mostra **quem** está perto; a linha de diagnóstico mostra se o **rádio**
está vivo. São coisas diferentes — radar vazio pode ser "ninguém por perto" ou
"rádio morto", e sem o contador de `tx` não dá para distinguir.

```
[LORA] tx=312 rx=298 descartados=2 | contatos=1 | ultimo rssi=-84 dBm snr=9 dB
```

| Sintoma | Significado |
|---|---|
| `tx` sobe, `rx` em 0 | ninguém transmitindo na mesma configuração — ou você está sozinho no ar |
| `descartados` sobe com `rx` parado | há outra rede LoRa na mesma frequência; o `magic` está fazendo o trabalho dele |
| `RÁDIO FORA` na tela | `begin()` falhou: veja o código no serial (`-3` = SPI/pinos, `-11/-12` = parâmetro fora da faixa do módulo) |

### Contatos no radar

Nesta fase todo contato é `ok`, ou `perdido` depois de 10 s sem pacote. **Nada
de inventar gravidade a partir de distância** — dois tratores em linhas
paralelas a 20 m dispararIam alarme o dia inteiro, e no terceiro dia o operador
arranca o fio. Quem decide risco é o CPA/TCPA, que vem depois.

A geometria (distância e rumo) está em [include/geo.h](include/geo.h), C++ puro
sem Arduino — é a base que o CPA/TCPA vai usar, e compila no PC para teste.

---

## Telemetria — buffer e descarga oportunista

O nó envia as leituras para a `argus-webapi`, mas **nunca com um POST por
leitura**. A fazenda não tem cobertura celular: o nó passa a maior parte da vida
sem rota para a internet. O desenho é:

```
GNSS ──> uma amostra a cada 5 s ──> buffer em RAM (600 amostras, ~50 min)
                                          │
              quando aparece uma rede conhecida (galpão, sede, 4G)
                                          ▼
                     lotes de até 50 ──> POST ──> 202 ──> limpa o lote
```

A ingestão é **idempotente por (device, ts)**, então reenviar o mesmo lote depois
de uma queda não duplica nada. Depois de perder o enlace, **replay é o caso
normal, não exceção**: `duplicates` alto é sinal de saúde.

### Credenciais

A chave **não vai para `config.h`** — esse arquivo é versionado. Ela fica em
`include/secrets.h`, que está no `.gitignore`. Sem esse arquivo o build para com
uma mensagem dizendo o que fazer, em vez de compilar sem credencial.

```c
#pragma once
#define ARGUS_DEVICE_KEY "trator-01.<segredo>"

// Rede de descarga (opcional). Sem estas duas linhas o nó só bufferiza.
// #define ARGUS_STA_SSID "wifi-do-galpao"
// #define ARGUS_STA_PASS "senha-do-galpao"
```

O prefixo da chave **tem** que casar com `DEVICE_CODE` (`config.h`), senão a API
responde 403 e o nó desliga o envio — é erro de configuração, não falha
transitória.

### Habilitando o envio

Enquanto `ARGUS_STA_SSID` não estiver definido, o nó **acumula e não envia** — a
UI mostra `sem enlace · buffer N/600`, que é o estado correto da Fase 1. Para
testar de verdade, descomente as duas linhas com uma rede que tenha internet e
regrave o firmware.

O AP da cabine continua no ar: o modo vira `AP+STA`, nunca station puro. Efeito
colateral do ESP32: os dois rádios compartilham canal, então ao associar na rede
do galpão o AP muda de canal e o celular do operador reconecta sozinho.

### Tratamento de status — o que cada código faz com o buffer

| Status | Significado | Ação |
|---|---|---|
| `202` | aceito | limpa as amostras enviadas, zera o backoff |
| `400` | payload malformado ou lote > 50 | **descarta o lote** e registra alto. Retentar é loop infinito com dado que nunca entra |
| `401` | chave inválida ou revogada | **preserva** o buffer, backoff de 15 min, `CHAVE REJEITADA` na UI |
| `403` | `deviceCode` ≠ chave | erro de configuração: **desliga o envio** até corrigir e reiniciar |
| `5xx`, timeout, sem rede | transitório | preserva o buffer, backoff exponencial de 5 s a 5 min |

`stored + duplicates` **menor que** `received` é normal: amostra inválida é
descartada sem derrubar o lote. Não é erro e não gera retentativa.

### O que nunca é enviado

- **Sem fix ou sem hora do GNSS, não há amostra.** Mandar `0,0` seria pior que
  não mandar: a coordenada está dentro da faixa válida, o backend aceita, e o
  painel passa a desenhar a máquina no Golfo da Guiné. Sem amostra, o painel
  mostra "sem fix" — que é a verdade.
- **Rumo congelado não vai.** `courseDeg` só é enviado quando é medição viva.
  Com o trator parado, o valor exibido é o último rumo conhecido — bom para a
  tela, mentira para o histórico.

### TLS: duas armadilhas que não parecem ser de TLS

**O relógio.** O ESP32 nasce em 1970 e o TLS compara a validade do certificado
com o relógio do sistema. Sem acertar a hora, **todo handshake falha** com um
erro que não menciona hora nenhuma. Quem acerta é o GNSS (`settimeofday()` a
partir do epoch da sentença NMEA) — coerente com a arquitetura: a hora vem do
satélite, nunca da rede. Consequência: sem fix não há envio, nem de amostras
antigas.

**A raiz.** Está embutida a `ISRG Root X1`, nunca o certificado folha — o folha
roda a cada 90 dias e quebraria a frota na primeira renovação. São **duas**
âncoras: o Let's Encrypt está migrando para a hierarquia `Root YR`, hoje
entregue cross-assinada pela X1, e no dia em que pararem de enviar o cross-sign
um nó que só confie na X1 para de subir dado sem log e sem sintoma. As duas
custam 1,3 kB de flash.

`setInsecure()` está fora de questão: funciona, é uma linha, e entrega a
`X-Device-Key` para qualquer um no caminho. Quem tem a chave escreve posição
falsa no rastro da máquina.

### Custo de memória

O envio roda numa **tarefa própria** (núcleo 0), não no `loop()`. O handshake
TLS custa segundos, e segurar o `loop()` por 3 s perde NMEA (a UART enche) e
congela o push SSE — que na tela aparece exatamente como "a placa travou".

| | |
|---|---|
| Buffer de amostras | 16,8 kB estáticos (600 × 28 B) |
| Montagem do JSON | 8 kB estáticos |
| Pilha da tarefa | 10 kB |
| Handshake TLS | ~40 kB de heap, transitório |

Buffer e JSON são estáticos de propósito: alocados no heap, fragmentariam justo
o bloco contíguo que o TLS vai pedir. O firmware loga `heap` antes e depois de
cada POST — **falta de heap e brownout dão o mesmo sintoma** (falha de
handshake), e só esse log separa os dois.

---

## Congelamento do rumo (COG)

O rumo do GNSS não vem de bússola. No u-blox ele é calculado por **desvio
Doppler** da portadora dos satélites — preciso, na ordem de 0,1 m/s, e sem
acumular erro de posição. Mas continua sendo a direção do **movimento**: com o
trator parado, o vetor tem módulo quase zero e a direção dele é ruído puro,
girando 360° aleatoriamente.

Abaixo de **0,6 m/s** (~2,16 km/h) o último rumo válido é segurado, e a tela
muda o selo de referencial para `PROA TRAVADA` — tracejado, âmbar, nomeado. O
limiar está em `COG_FREEZE_MPS` (`include/config.h`).

Isso não é cosmético: o rumo relativo de cada contato no radar é calculado em
cima desse valor. Sem rumo próprio não há "esquerda", e a tela cai para
norte-acima em vez de chutar um lado.

A lógica está isolada em [include/heading_hold.h](include/heading_hold.h), em
C++ puro sem dependência de Arduino — vai ser reusada pelo núcleo de detecção
na Fase 2, que precisa compilar também no PC.

---

## Estrutura

```
include/
  pins.h             pinos — é o arquivo que você mexe para testar a placa
  config.h           SSID, senha, baud, intervalos, limiar de COG, API
  secrets.h          chave do device e rede de descarga — NÃO versionado
  heading_hold.h     congelamento de rumo (C++ puro, sem Arduino)
  board.h            I²C: scan em runtime + rails do AXP2101
  gnss.h             leitura NMEA + snapshot + epoch + diagnóstico
  webui.h            AP + LittleFS + SSE
  telemetry.h        buffer + descarga oportunista
  ca_argus_api.h     raízes TLS embutidas (geradas, não editar à mão)
src/
  main.cpp           setup/loop
  board.cpp  gnss.cpp  webui.cpp  telemetry.cpp
data/
  index.html         a página inteira
```
