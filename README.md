# Relógio Correio com ESP32

Projeto pessoal de um **relógio inteligente com ESP32 + LCD 16x2** que recebe mensagens enviadas por um site.

O fluxo funciona assim:

1. A pessoa envia uma mensagem no site.
2. O site grava essa mensagem em uma planilha do Google.
3. Um Google Apps Script expõe os dados da planilha como endpoint HTTP.
4. O ESP32 faz requisições periódicas nesse endpoint para buscar mensagens novas.

## Funcionalidades

- Exibição de hora e data sincronizadas por NTP.
- Leitura de temperatura/umidade com sensor DHT11.
- Caixa de entrada com mensagens vindas da internet.
- Navegação por botões físicos.
- Buzzer para alertas sonoros.
- Tela de configuração (som e luz do LCD).
- Atualização automática de mensagens em background.

## Arquivos do projeto

- `versaoFinal.ino`: versão principal (relógio + mensagens + sensores + interface).
- `relogioLcd.ino`: versão focada em relógio/NTP no LCD.
- `testeMensagem.ino`: teste simples de requisição HTTP para endpoint de mensagens.

## Hardware utilizado

- ESP32
- LCD 16x2 com interface I2C (endereço `0x27`)
- Sensor DHT11
- Buzzer
- Módulo de botões analógicos

## Bibliotecas

- `WiFi.h`
- `WiFiClientSecure.h`
- `HTTPClient.h`
- `time.h`
- `Wire.h`
- `LiquidCrystal_I2C.h`
- `DHT.h`
- `Preferences.h`

## Arquitetura da comunicação

O ESP32 consulta um endpoint do Google Apps Script (`MSG_URL`) e recebe as mensagens em texto.

Formato esperado por linha:

```txt
remetente|mensagem|YYYY-MM-DDTHH:MM:SS
```

Exemplo:

```txt
Joao|Chego em 10 minutos|2026-02-20T14:35:00
Maria|Nao esquece a reuniao|2026-02-20T15:10:22
```

Se não houver mensagens, o endpoint pode retornar `EMPTY`.

## Como configurar

1. Abra o arquivo `.ino` na Arduino IDE.
2. Defina sua rede Wi-Fi nas constantes:
   - `WIFI_SSID`
   - `WIFI_PASS`
3. Configure a URL do seu Apps Script em `MSG_URL`.
4. Instale as bibliotecas necessárias na Arduino IDE.
5. Selecione a placa ESP32 e a porta correta.
6. Faça upload.

## Sobre o backend (site + Google Planilhas)

Este repositório contém o firmware do ESP32.
O backend segue a ideia abaixo:

- Frontend web envia mensagens.
- Mensagens são registradas em uma planilha Google.
- Google Apps Script lê a planilha e responde para o ESP32.

## Updates futuras

- Envio de confirmação de leitura.
- Fila de mensagens maior (com paginação no servidor).
- Autenticação do endpoint.
- Criptografia e validação do conteúdo.
- Suporte a OTA (atualização remota do firmware).

## Observações importantes

- O projeto usa `client.setInsecure()` nas requisições HTTPS para simplificar testes. Em produção, o ideal é validar certificado.

## Licença

Este projeto está sob a licença MIT. Veja o arquivo `LICENSE`.
