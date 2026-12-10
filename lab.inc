// ==== AK_LAB_C_BEGIN ====
// مختبر الصوت (AK AudioLab) — DSP نقي بلغة C فقط، بلا أي اعتماد على UIKit/AVFoundation.
// يُختبر بمعزل عن اللعبة في engine-test/lab-test.c (نفس طريقة engine.inc). أي تعديل هنا يُنسخ للملفين.
//   1) فلتر الصوت (EQ): بايكواد RBJ — يقابل AVAudioUnitEQ في AVAudioDeviceTestService.
//   2) ارتباط متقاطع مُطبَّع — يقابل calculateCrossCorrelationPeak في AVAudioDeviceTestService.
#define AK_EQ_MAXSEC 2
typedef struct { float b0, b1, b2, a1, a2; } AKBiq;
typedef struct {
    int mode, sr, nsec;
    AKBiq s[AK_EQ_MAXSEC];
    float z[AK_EQ_MAXSEC][2][2];   // [قسم][قناة][z1,z2]
} AKEQ;

static void AKBiqSet(AKBiq *q, double b0, double b1, double b2, double a0, double a1, double a2) {
    q->b0 = (float)(b0 / a0); q->b1 = (float)(b1 / a0); q->b2 = (float)(b2 / a0);
    q->a1 = (float)(a1 / a0); q->a2 = (float)(a2 / a0);
}
static void AKBiqLP(AKBiq *q, double sr, double f, double Q) {
    double w = 2.0 * M_PI * f / sr, c = cos(w), al = sin(w) / (2.0 * Q);
    AKBiqSet(q, (1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
}
static void AKBiqHP(AKBiq *q, double sr, double f, double Q) {
    double w = 2.0 * M_PI * f / sr, c = cos(w), al = sin(w) / (2.0 * Q);
    AKBiqSet(q, (1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
}
static void AKBiqPeak(AKBiq *q, double sr, double f, double Q, double dB) {
    double A = pow(10.0, dB / 40.0), w = 2.0 * M_PI * f / sr, c = cos(w), al = sin(w) / (2.0 * Q);
    AKBiqSet(q, 1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
}
static void AKBiqLowShelf(AKBiq *q, double sr, double f, double Q, double dB) {
    double A = pow(10.0, dB / 40.0), w = 2.0 * M_PI * f / sr, c = cos(w), al = sin(w) / (2.0 * Q);
    double be = 2.0 * sqrt(A) * al;
    AKBiqSet(q, A * ((A + 1) - (A - 1) * c + be), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - be),
                (A + 1) + (A - 1) * c + be, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - be);
}

// الأوضاع: 0 OFF · 1 وضوح الكلام · 2 قطع الدمدمة · 3 تنعيم الحدّة · 4 باص
static void AKEQSetup(AKEQ *e, int mode, int sr) {
    memset(e, 0, sizeof *e);
    e->mode = mode; e->sr = sr; e->nsec = 0;
    if (sr < 8000 || sr > 192000) return;
    switch (mode) {
        case 1: AKBiqHP(&e->s[0], sr, 100, 0.707); AKBiqPeak(&e->s[1], sr, 2800, 1.0, 4.0); e->nsec = 2; break;
        case 2: AKBiqHP(&e->s[0], sr, 220, 0.707); e->nsec = 1; break;
        case 3: AKBiqLP(&e->s[0], sr, 5000, 0.707); e->nsec = 1; break;
        case 4: AKBiqLowShelf(&e->s[0], sr, 150, 0.707, 5.0); e->nsec = 1; break;
        default: break;
    }
}
static inline float AKFlush(float v) { return (v > -1e-20f && v < 1e-20f) ? 0.0f : v; }
static inline float AKSoft(float x) {   // ليميتر ناعم فوق 0.85 (نفس منطق DSSoftLimit) حتى لا يتحول رفع الترددات إلى تقطيع
    const float T = 0.85f; float a = fabsf(x);
    if (a <= T) return x;
    float o = T + (1.0f - T) * tanhf((a - T) / (1.0f - T));
    return x < 0 ? -o : o;
}
static inline float AKEQTick(AKEQ *e, int ch, float x) {
    for (int k = 0; k < e->nsec; k++) {
        const AKBiq *q = &e->s[k]; float *z = e->z[k][ch];
        float y = q->b0 * x + z[0];
        z[0] = AKFlush(q->b1 * x - q->a1 * y + z[1]);
        z[1] = AKFlush(q->b2 * x - q->a2 * y);
        x = y;
    }
    return AKSoft(x);
}
// يعالج قناة واحدة بالمكان: n عيّنة، stride = المسافة بين عيّنات القناة (مُشبَك: عدد القنوات، منفصل: 1). ch = 0 أو 1
static void AKEQRunF32(AKEQ *e, int ch, float *p, size_t n, size_t stride) {
    if (e->nsec <= 0 || ch < 0 || ch > 1) return;
    for (size_t i = 0; i < n; i++) p[i * stride] = AKEQTick(e, ch, p[i * stride]);
}
static void AKEQRunI16(AKEQ *e, int ch, int16_t *p, size_t n, size_t stride) {
    if (e->nsec <= 0 || ch < 0 || ch > 1) return;
    for (size_t i = 0; i < n; i++) {
        float y = AKEQTick(e, ch, (float)p[i * stride] * (1.0f / 32768.0f)) * 32767.0f;
        p[i * stride] = (int16_t)lrintf(y > 32767.0f ? 32767.0f : (y < -32768.0f ? -32768.0f : y));
    }
}

// ---- مازج القنوات (يقابل المازج متعدد القنوات في AVAudioDeviceTestService) ----
// الأوضاع: 1 كل الصوت في اليسار (اليمين صامت) · 2 كل الصوت في اليمين (اليسار صامت) · 3 مونو (القناتان متساويتان)
// يدمج القناتين بمتوسطهما (لا يضيع صوت متكلم مُوجَّه لجهة واحدة) فلا يتجاوز الناتج حدود الدخل.
static void AKStereoF32(int mode, float *L, float *R, size_t n, size_t stride) {
    if (mode < 1 || mode > 3) return;
    for (size_t i = 0; i < n; i++) {
        float m = 0.5f * (L[i * stride] + R[i * stride]);
        L[i * stride] = (mode == 2) ? 0.0f : m;
        R[i * stride] = (mode == 1) ? 0.0f : m;
    }
}
static void AKStereoI16(int mode, int16_t *L, int16_t *R, size_t n, size_t stride) {
    if (mode < 1 || mode > 3) return;
    for (size_t i = 0; i < n; i++) {
        int16_t m = (int16_t)(((int)L[i * stride] + (int)R[i * stride]) / 2);
        L[i * stride] = (mode == 2) ? 0 : m;
        R[i * stride] = (mode == 1) ? 0 : m;
    }
}

// ---- إشارة الاختبار: Chirp خطي بنافذة Hann (ارتباطه الذاتي حاد، فيعطي قمة واضحة) ----
static void AKChirp(float *out, int n, int sr, double f0, double f1, double amp) {
    double T = (double)n / sr, k = (f1 - f0) / T;
    for (int i = 0; i < n; i++) {
        double t = (double)i / sr;
        double win = 0.5 * (1.0 - cos(2.0 * M_PI * i / (double)(n > 1 ? n - 1 : 1)));
        out[i] = (float)(amp * win * sin(2.0 * M_PI * (f0 * t + 0.5 * k * t * t)));
    }
}
// تقليل معدل العيّنات بمتوسط k عيّنات (فلتر بسيط كافٍ لأن الإشارة أقل من 6kHz). يرجع عدد العيّنات الخارجة
static int AKDecimate(const float *x, int n, int k, float *out) {
    if (k < 1) k = 1;
    int m = n / k;
    for (int i = 0; i < m; i++) { double s = 0; for (int j = 0; j < k; j++) s += x[i * k + j]; out[i] = (float)(s / k); }
    return m;
}
// ارتباط متقاطع مُطبَّع: يبحث عن الإزاحة lag (بالعيّنات، 0..maxLag) التي تجعل ref (طول n) أشبه بنافذة من cap (طول m).
// يرجع lag الأفضل (أو -1 عند الفشل)، و*peak = قيمة الارتباط المُطبَّع (0..1)، و*frac = تحسين شبه-عيّنة (-0.5..0.5).
static int AKXCorrPeak(const float *ref, int n, const float *cap, int m, int maxLag, float *peak, float *frac) {
    if (peak) *peak = 0;
    if (frac) *frac = 0;
    if (!ref || !cap || n < 8 || m < n) return -1;
    int last = m - n; if (last > maxLag) last = maxLag;
    if (last < 0) return -1;
    double er = 0; for (int i = 0; i < n; i++) er += (double)ref[i] * ref[i];
    if (er <= 1e-12) return -1;
    double *cs = (double *)malloc((size_t)(m + 1) * sizeof(double));
    double *cv = (double *)malloc((size_t)(last + 1) * sizeof(double));
    if (!cs || !cv) { free(cs); free(cv); return -1; }
    cs[0] = 0; for (int i = 0; i < m; i++) cs[i + 1] = cs[i] + (double)cap[i] * cap[i];
    int bl = 0; double bv = -2;
    for (int l = 0; l <= last; l++) {
        double dot = 0; const float *c = cap + l;
        for (int i = 0; i < n; i++) dot += (double)ref[i] * c[i];
        double ec = cs[l + n] - cs[l];
        double v = ec > 1e-12 ? dot / sqrt(er * ec) : 0;
        cv[l] = v;
        if (v > bv) { bv = v; bl = l; }
    }
    if (frac && bl > 0 && bl < last) {
        double d = cv[bl - 1] - 2 * cv[bl] + cv[bl + 1];
        if (fabs(d) > 1e-12) { double f = 0.5 * (cv[bl - 1] - cv[bl + 1]) / d; if (f > 0.5) f = 0.5; if (f < -0.5) f = -0.5; *frac = (float)f; }
    }
    if (peak) *peak = (float)(bv < 0 ? 0 : (bv > 1 ? 1 : bv));
    free(cs); free(cv);
    return bl;
}
// ==== AK_LAB_C_END ====
