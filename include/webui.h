#pragma once

// ============================================================================
//  webui - AP Wi-Fi + LittleFS + pagina + SSE.
//
//  SSE (EventSource) e nao WebSocket: o fluxo e unidirecional servidor ->
//  navegador, o SSE reconecta sozinho sem codigo de retry e custa menos RAM
//  por cliente no ESP32.
// ============================================================================

void webBegin();
void webTick();   // push do estado a cada SSE_INTERVAL_MS
