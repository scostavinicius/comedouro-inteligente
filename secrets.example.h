// Modelo de credenciais (rede WiFi e Adafruit IO).
//
// 1. Copie este arquivo para "secrets.h" (no Wokwi: botao "+"
//    ao lado das abas -> New file -> secrets.h).
// 2. Preencha com os seus dados (io.adafruit.com -> icone da
//    chave amarela "My Key").
//
// O secrets.h esta no .gitignore e NAO deve ir para o GitHub.

#pragma once

// Rede WiFi do circuito fisico. No Wokwi, apague estas
// duas linhas: sem elas e usada a rede "Wokwi-GUEST".
#define WIFI_SSID     "SUA_REDE"
#define WIFI_SENHA    "SUA_SENHA"

#define AIO_USUARIO   "SEU_USUARIO_ADAFRUIT"
#define AIO_CHAVE     "SUA_AIO_KEY"
