#pragma once

// ============================================================================
//  HeadingHold - congelamento do rumo (COG) em baixa velocidade.
//
//  C++ puro, sem Arduino: esta classe vai ser reusada pelo nucleo de deteccao
//  (CPA/TCPA) na Fase 2 e precisa compilar tambem no PC para teste.
//
//  Motivo: o COG do GNSS nao vem de bussola, vem da diferenca entre posicoes
//  sucessivas. Com o trator parado, o "movimento" observado e ruido de
//  multipath e o rumo gira 360 graus aleatoriamente. Segurar o ultimo rumo
//  valido e mais correto do que exibir ruido - o trator parado continua
//  apontando para onde estava apontando.
// ============================================================================
class HeadingHold {
public:
    explicit HeadingHold(float minSpeedMps) : minSpeed_(minSpeedMps) {}

    // speedMps: velocidade sobre o solo em m/s.
    // valid: true quando o GNSS reporta rumo e velocidade utilizaveis.
    void update(float courseDeg, float speedMps, bool valid) {
        if (!valid) { frozen_ = true; return; }
        if (speedMps < minSpeed_) { frozen_ = true; return; }  // segura o ultimo
        course_ = normalize(courseDeg);
        has_    = true;
        frozen_ = false;
    }

    // Ha algum rumo para mostrar (o atual ou o ultimo congelado).
    bool has() const { return has_; }

    // O valor exibido e o ultimo congelado, nao o instantaneo.
    bool frozen() const { return has_ && frozen_; }

    float course() const { return course_; }

    void reset() { has_ = false; frozen_ = true; course_ = 0.0f; }

private:
    static float normalize(float d) {
        while (d < 0.0f)     d += 360.0f;
        while (d >= 360.0f)  d -= 360.0f;
        return d;
    }

    float minSpeed_;
    float course_ = 0.0f;
    bool  has_    = false;
    bool  frozen_ = true;
};
