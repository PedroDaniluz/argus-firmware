#pragma once

// ============================================================================
//  board - o unico lugar com codigo especifico de placa.
//
//  Tudo que depende de hardware embarcado mora aqui; GNSS, AP, pagina e
//  telemetria nao sabem em qual placa estao rodando.
// ============================================================================

// Inicializa I2C e energiza o que alimenta o GNSS, NA ORDEM CERTA PARA A PLACA
// - e a ordem e oposta entre elas:
//
//   T-Beam V1.2   I2C primeiro: o AXP2101 e um dispositivo I2C, e e ele quem
//                 liga o rail do NEO-6M.
//   Heltec V3     Vext primeiro: os pull-ups do I2C ficam do lado do OLED, que
//                 e alimentado pelo Vext. Escanear antes deixa o barramento
//                 sem pull-up e cada endereco vai ate o timeout.
//
// Uma funcao so justamente para essa ordem nao virar decisao de quem chama.
void boardBegin();
