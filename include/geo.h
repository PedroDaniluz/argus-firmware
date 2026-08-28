#pragma once
#include <math.h>

// ============================================================================
//  geo - conversao de coordenadas para o plano local, em metros.
//
//  C++ puro, sem Arduino: compila tambem no PC. E a base do nucleo de deteccao
//  da Fase 2 - CPA/TCPA e algebra vetorial simples DEPOIS que as posicoes
//  viram metros num plano comum. Fazer a conta direto em graus e o caminho
//  curto para bugs de latitude (um grau de longitude nao vale a mesma coisa
//  em lugares diferentes do planeta).
//
//  Projecao equirretangular em torno de um ponto de referencia. Para as
//  distancias deste produto (metros a poucos quilometros) o erro e
//  desprezivel, e custa uma fracao do que custaria haversine em ponto
//  flutuante de software.
// ============================================================================

static const double GEO_EARTH_R = 6371000.0;   // raio medio, metros
static const double GEO_DEG2RAD = 0.017453292519943295;
static const double GEO_RAD2DEG = 57.29577951308232;

// Deslocamento de (lat, lon) em relacao a (refLat, refLon), em metros.
// east: positivo para leste. north: positivo para norte.
inline void geoLocalOffset(double refLat, double refLon,
                           double lat, double lon,
                           double& east, double& north) {
    const double cosRef = cos(refLat * GEO_DEG2RAD);
    east  = (lon - refLon) * GEO_DEG2RAD * GEO_EARTH_R * cosRef;
    north = (lat - refLat) * GEO_DEG2RAD * GEO_EARTH_R;
}

inline double geoDistance(double refLat, double refLon, double lat, double lon) {
    double e, n;
    geoLocalOffset(refLat, refLon, lat, lon, e, n);
    return sqrt(e * e + n * n);
}

// Rumo ABSOLUTO de (refLat, refLon) para (lat, lon), em graus, 0 = norte.
// Absoluto e nao relativo de proposito: converter para "esquerda/direita"
// exige saber a propria proa, e isso e decisao da tela, que sabe se a proa
// atual e confiavel. Ver a secao de referencial no SCOPE.
inline double geoBearing(double refLat, double refLon, double lat, double lon) {
    double e, n;
    geoLocalOffset(refLat, refLon, lat, lon, e, n);
    double deg = atan2(e, n) * GEO_RAD2DEG;
    return deg < 0.0 ? deg + 360.0 : deg;
}
