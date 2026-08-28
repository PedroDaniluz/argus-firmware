# ARGUS — escopo do projeto

Documento de referência entre sessões. Descreve **onde o produto vai chegar**,
**por que as decisões foram tomadas** e **o que já foi descartado**.

O motivo de cada decisão é a parte que importa. Sem ele, alguém — inclusive
uma sessão futura minha — "simplifica" a decisão e reintroduz o problema que
ela resolvia.

---

## Problema

Alerta de colisão entre tratores em fazenda **sem cobertura celular**. Máquinas
grandes, visibilidade ruim (poeira, canavial alto, ângulos mortos), ruído de
cabine de 85–100 dB. O operador precisa saber que outra máquina está em rota de
convergência antes de vê-la.

---

## Decisões de arquitetura já tomadas

### 1. Detecção local e autônoma

O alerta é calculado e acionado **dentro da cabine**, a partir de dados
recebidos direto dos outros tratores por rádio. Nunca passa por servidor,
gateway ou internet.

**Por quê:** a fazenda não tem cobertura celular — essa é a premissa do
produto, não um detalhe de implementação. Se o alerta dependesse de
infraestrutura, ele falharia exatamente onde é necessário. Se o servidor cair,
se o gateway queimar, se a sede perder energia, **os tratores continuam se
alertando com a mesma eficácia**. A função de segurança não tem ponto único de
falha fora da cabine.

### 2. Telemetria é camada observadora

O envio de posições para a API é estritamente para visualização e histórico.
Pode falhar inteira — cair, atrasar, perder dados — **sem afetar a segurança**.

**Por quê:** separar as duas camadas evita a tentação de acoplar o alerta ao
backend "já que os dados passam por lá". No dia em que passar, a decisão 1 está
morta e ninguém percebe até o servidor cair.

### 3. Alerta por geometria de convergência (CPA/TCPA), nunca por limiar de distância

O gatilho é o ponto de aproximação máxima (*Closest Point of Approach*) e o
tempo até ele (*Time to CPA*), calculados a partir de posição e vetor
velocidade dos dois nós.

**Por quê:** limiar simples de distância faz dois tratores arando **linhas
paralelas a 20 m** dispararem alarme o dia inteiro, sem nunca haver risco. No
terceiro dia o operador arranca o fio do buzzer, e aí o sistema não existe
mais. Alarme que toca sem risco é pior que alarme nenhum: ele treina o operador
a ignorar. A geometria distingue "perto" de "convergindo", que é a pergunta
real.

### 4. Timestamp sempre do GNSS, nunca do servidor e nunca do RTC local

**Por quê:** hora atômica de satélite, precisa e sem deriva, idêntica em todos
os nós sem nenhuma sincronização. RTC de ESP32 deriva; hora de servidor exige
conectividade (que não existe) e chega com latência variável. É essencial para
o replay de dados bufferizados: uma amostra guardada por 6 h e enviada depois
tem que carregar **a hora em que foi medida**, não a hora em que foi enviada.

### 5. Uma única implementação da lógica de detecção

O núcleo (CPA/TCPA, geometria, histerese) fica em **C++ puro, sem dependência
de Arduino**, compilável também no PC para teste.

**Por quê:** duas implementações — uma no firmware, outra "de referência" no
backend ou num script de teste — divergem em semanas, e você acaba validando a
errada. Uma implementação, testada no PC onde o ciclo é de segundos em vez de
um upload de 40 s.

O primeiro pedaço desse núcleo já existe: `include/heading_hold.h`, que não
inclui `Arduino.h`.

---

## Fases

### Fase 1 — nó único (feita)

GNSS + AP Wi-Fi + página com posição ao vivo + diagnóstico de GNSS no serial.
Sem rádio, sem detecção, sem API. Serve para validar hardware, alimentação do
GNSS, pinagem e a interface de cabine.

### Fase 2 — rádio LoRa e detecção

**Transporte implementado**; a detecção é o que falta.

- Broadcast de posição a **1 Hz** entre os nós. ✅ (`lora.cpp`, pacote binário
  de 20 bytes)
- **Parâmetros de rádio centralizados num único header.** ✅
  (`include/lora_params.h`) Divergência de frequência, *spreading factor*,
  largura de banda, *coding rate* ou *sync word* entre dois nós causa
  **silêncio absoluto: sem erro, sem log, sem sintoma**. É o bug mais difícil
  de achar em LoRa, porque se parece com hardware queimado.
- Geometria (distância e rumo) em C++ puro. ✅ (`include/geo.h`)
- Detecção CPA/TCPA local, com **histerese nas transições de estado**: entrar
  em alerta e sair de alerta usam limiares diferentes, senão o estado oscila na
  fronteira e o alarme pisca. ⬜
- Buzzer. ⬜ (Fase 5)

Enquanto o CPA/TCPA não existe, **todo contato ouvido entra como `ok`** e vira
`perdido` após 10 s sem pacote. A tentação de "só marcar vermelho quem estiver
perto" está descartada na decisão 3 — e é justamente na ausência da detecção
que ela aparece mais tentadora.

#### Identidade do nó mora junto da chave da API

`ARGUS_NODE_ID`, `ARGUS_NODE_NUM` e `ARGUS_DEVICE_KEY` ficam no mesmo bloco de
`secrets.h`, selecionado pela placa. **Por quê:** o prefixo da chave tem que
casar com o `deviceCode`, senão a API responde 403 — e 403 não se resolve com
retentativa, é erro de configuração que desliga o envio. Separar identidade e
credencial em lugares diferentes é criar a chance de alguém trocar uma e
esquecer a outra.

Efeito colateral útil: gravar a outra placa não exige editar nada. Heltec V3 é
`trator-02`, T-Beam é `trator-01`.

#### Colisão sem sincronismo

Dois nós com período fixo de 1 s que subam juntos colidem para sempre. Hoje há
jitter aleatório de até 250 ms, que quebra o passo. O caminho melhor é TDMA
usando a hora do GNSS, que já é comum a todos os nós — mas exige o **PPS**
ligado: sem ele o erro de fase entre nós chega a centenas de ms e o slot não
fecha. Fica registrado como o próximo passo se a colisão virar problema com
mais nós no ar.

A interface da cabine já está pronta para essa fase: o radar ocupa o espaço
nobre da tela e passa a plotar contatos assim que o firmware incluir o campo
`peers` no JSON do SSE (contrato no README). Enquanto não vier, mostra
`SEM CONTATO` — nunca dado inventado.

#### Referencial de orientação — decisão tomada

A pergunta que a tela existe para responder é **"de que lado ele vem?"**. A
direção absoluta até o outro nó é geometria pura com as duas coordenadas, sempre
disponível. O que falta para virar "esquerda" é a **orientação própria**, e o
GNSS não entrega isso de forma incondicional: ele dá COG, a direção do
*movimento* (por Doppler, não por diferença de posições), não a direção para
onde a máquina *aponta*.

A tela declara em qual dos três referenciais está, sempre visível:

| Referencial | Quando | O que promete |
|---|---|---|
| `PROA` | andando acima de `COG_FREEZE_MPS` | lado relativo confiável |
| `PROA TRAVADA` | parado, com rumo anterior válido | lado relativo estimado — vale até esterçar parado |
| `NORTE` | nunca houve rumo | **não promete lado**: vira norte-acima e o símbolo próprio deixa de ser seta |

**O motivo:** fingir que sabe o lado sem saber a proa é a única mentira
perigosa que essa tela pode contar. Um alerta de "esquerda" errado é pior que
"não sei de que lado" — manda o operador olhar para o lado oposto ao perigo.

**Lacuna conhecida:** dando ré acima do limiar, o COG aponta 180° ao contrário
do nariz da máquina e o lado exibido inverte. Abaixo do limiar o congelamento
já protege (o trator mantém a última proa). Acima, não há proteção com GNSS
sozinho.

#### Giroscópio (IMU) — caminho de evolução, não dependência

O caminho simples é o acima: COG com degradação declarada, custo zero, já
implementado. Se a medição em campo mostrar tempo demais em `PROA TRAVADA` ou
`NORTE`, o próximo passo é **fundir um giroscópio** (MPU-6050 ou similar, já
disponível em bancada) com o COG:

- o giro mantém a orientação com a máquina parada e durante manobra, que é
  exatamente onde o GNSS não tem o que dizer;
- ele deriva alguns graus por minuto, e o COG zera essa deriva sempre que
  estiver válido — um corrige o defeito do outro;
- resolve também parte do problema da ré, porque a rotação do chassi é medida
  independentemente do sentido do deslocamento.

**Critério de decisão, para não virar palpite:** medir em campo a fração do
tempo de operação em cada referencial. Se `PROA` cobrir a operação real, o
problema morreu sozinho e o IMU nunca entra. O T-Beam V1.2 não tem IMU
embarcado — é hardware adicional, ainda que barato.

**Descartado:** magnetômetro. Motor, alternador, hidráulico e implemento de aço
distorcem o campo, e a calibração muda a cada troca de implemento. **Adiado por
custo:** GNSS de dupla antena, que dá proa verdadeira e é imune à ré — é o que
os pilotos automáticos agrícolas usam, e é a resposta definitiva se o giro não
bastar.

Nota de flash, que agora depende da placa:

| Placa | App | Partição | Folga |
|---|---|---|---|
| T-Beam V1.2 | 1,13 MB | 1,25 MB | **86,4% — no limite** |
| Heltec V3 | 1,05 MB | 3,34 MB | 31,3% — sobra |

O T-Beam é quem aperta: com o rádio incluído sobram ~180 kB. A detecção
CPA/TCPA cabe, mas o buzzer e o endurecimento da Fase 5 provavelmente vão pedir
uma tabela de partições sem OTA. Cortar funcionalidade é a última opção. No
Heltec o problema não existe.

O rádio também difere: **SX1276 no T-Beam, SX1262 no Heltec V3**. A lib precisa
suportar os dois, e os parâmetros de rádio continuam num header único — dois
chips diferentes tornam a divergência de parâmetros ainda mais fácil de
acontecer, e o sintoma continua sendo silêncio absoluto.

### Fase 3 — telemetria para a API

**Transporte implementado** (buffer + descarga oportunista sobre HTTPS). Falta
o restante da fase: formato binário compacto e o front Next.js.

- Buffer local com **replay** quando a conexão volta. ✅
- Envio **em lote** (até 50 amostras por request). ✅
- **Ingestão idempotente no servidor** por (nó, timestamp GNSS): depois de um
  replay as amostras chegam duplicadas e fora de ordem, e isso é o caso normal,
  não exceção. ✅
- Formato binário compacto. ⬜ (hoje JSON: ~100 bytes por amostra)
- Backend Spring Boot + PostgreSQL; front Next.js consumindo a API. ⬜

#### HTTPS agora, MQTT depois — por que isso não contradiz a decisão anterior

Esta seção dizia **"transporte por MQTT em vez de HTTP"**, com o motivo: o
handshake TLS no ESP32 custa 2–4 s e muita RAM, e pagar isso *por amostra* é
inviável.

O motivo continua válido — e é justamente por isso que o desenho implementado
**não paga por amostra**. Um handshake carrega até 50 amostras, e só acontece
quando o nó encosta numa rede conhecida. Numa descarga de 600 amostras
bufferizadas são 12 handshakes, não 600. O custo que a decisão queria evitar é
o do POST síncrono por leitura, que não existe aqui.

MQTT volta a ser a resposta certa quando o nó tiver enlace **permanente** e
publicar continuamente — cenário do gateway da Fase 4, não do trator. Não
troque HTTPS por MQTT enquanto o padrão for "offline por horas, descarrega em
minutos": a sessão persistente do MQTT não tem o que persistir.

#### Hora do sistema vem do GNSS, e isso é requisito de TLS

O relógio do ESP32 nasce em 1970. O TLS compara a validade do certificado com o
relógio do sistema, então **sem acertar a hora todo handshake falha** — com uma
mensagem que não menciona hora nenhuma. Quem acerta é o GNSS (`settimeofday()`
a partir do epoch da sentença NMEA), o que fecha exatamente com a decisão 4: a
hora vem do satélite, nunca da rede.

Consequência prática: **sem fix não há envio**, nem mesmo de amostras antigas
já bufferizadas. Não é limitação, é a ordem natural — sem fix também não há
amostra nova para enviar.

#### Âncora de confiança: duas raízes, não uma

A raiz embutida é `ISRG Root X1`, nunca o certificado folha (que roda a cada 90
dias e quebraria a frota inteira na primeira renovação). Mas o Let's Encrypt
está migrando para a hierarquia `Root YR`, hoje entregue cross-assinada pela X1.
No dia em que pararem de enviar o cross-sign, um nó que só confie na X1 para de
subir dado **sem log e sem sintoma**, no meio da lavoura. Por isso as duas
raízes estão embutidas: custa 1,3 kB de flash e o nó atravessa a transição
sozinho.

`setInsecure()` está descartado explicitamente: funciona, é uma linha, e entrega
a `X-Device-Key` para qualquer um no caminho. Quem tem a chave escreve posição
falsa no rastro da máquina.

### Fase 4 — gateway central

Nó fixo na sede recebendo por LoRa de longo alcance e repassando para a API.
Estende a cobertura de telemetria sem tocar na camada de segurança.

### Fase 5 — endurecimento físico

- Alimentação protegida contra picos da rede elétrica do trator (alternador de
  24 V dá transientes que matam regulador de bancada).
- Vedação contra poeira e lavagem.
- **Antena fora da cabine metálica** — cabine é gaiola de Faraday; antena
  dentro reduz o alcance a uma fração.
- **Teste de antena por unidade antes de ir a campo.** Antena de GPS é item de
  qualidade irregular e falha em silêncio: o receptor continua respondendo
  normalmente e simplesmente nunca vê satélite. Já ocorreu na Fase 1. Com
  frota, isso vira um trator que "não aparece no mapa" e ninguém sabe por quê.
- Buzzer em GPIO dedicado.

---

## Escopo negativo — avaliado e descartado

Listado aqui para **não ser reintroduzido** numa sessão futura.

### UWB (ultra-wideband)

Descartado. Precisão de 10 cm é irrelevante para um objeto de 5 m de
comprimento — o erro do GNSS já é menor que o próprio trator. Alcance de ~40 m
é insuficiente: a 20 km/h dois tratores convergindo fecham 40 m em poucos
segundos, tarde demais para reagir. E UWB dá distância, não **direção** — sem
vetor não há CPA/TCPA.

### Machine learning no núcleo de detecção

Descartado. Colisão é **geometria determinística**: duas posições, dois vetores,
uma solução fechada. Não há incerteza que um modelo resolveria melhor. Além
disso não existe dado de treino rotulado — colisões reais são raras e ninguém
as anota. Um modelo aqui seria menos preciso, não auditável e impossível de
justificar quando o alarme não tocar.

### Banco de série temporal dedicado (InfluxDB, TimescaleDB)

Descartado. O volume é da ordem de **13 GB/ano** — Postgres puro resolve com
índice e particionamento por data. Um banco a mais é um serviço a mais para
operar, monitorar e fazer backup, em troca de nada nessa escala.
