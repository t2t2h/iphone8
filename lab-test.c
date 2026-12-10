#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include "lab.inc"

static int fails = 0;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("  ✗ FAIL: "); printf(__VA_ARGS__); printf("\n"); } else { printf("  ✓ "); printf(__VA_ARGS__); printf("\n"); } } while (0)

// يقيس كسب (dB) لنغمة جيبية بعد الفلتر (يتجاهل أول 0.5 ثانية لاستقرار الفلتر)
static double gain_db(int mode, int sr, double f, double amp) {
    AKEQ e; AKEQSetup(&e, mode, sr);
    int n = sr * 2; float *x = malloc(n * 4);
    for (int i = 0; i < n; i++) x[i] = (float)(amp * sin(2 * M_PI * f * i / sr));
    AKEQRunF32(&e, 0, x, n, 1);
    double si = 0, so = 0;
    for (int i = sr / 2; i < n; i++) { double a = amp * sin(2 * M_PI * f * i / sr); si += a * a; so += (double)x[i] * x[i]; }
    free(x);
    return 10 * log10((so + 1e-30) / (si + 1e-30));
}
static uint32_t rs = 12345;
static float rnd(void) { rs = rs * 1664525u + 1013904223u; return ((rs >> 8) & 0xFFFF) / 32768.0f - 1.0f; }

int main(void) {
    printf("== 1) استجابة الفلتر (EQ) عند 48kHz و44.1kHz\n");
    int srs[2] = {48000, 44100};
    for (int si = 0; si < 2; si++) {
        int sr = srs[si];
        printf(" -- sr=%d\n", sr);
        // وضع 1: وضوح الكلام = HPF100 + Peak +4dB عند 2.8k
        double g50 = gain_db(1, sr, 50, 0.1), g1k = gain_db(1, sr, 1000, 0.1), g28 = gain_db(1, sr, 2800, 0.1), g10 = gain_db(1, sr, 10000, 0.1);
        CHECK(g50 < -9, "وضوح: 50Hz مخفَّض (%.1f dB)", g50);
        CHECK(fabs(g1k) < 2.0, "وضوح: 1kHz قريب من 0 (%.1f dB)", g1k);
        CHECK(g28 > 3.0 && g28 < 5.0, "وضوح: 2.8kHz مرفوع ~+4 (%.1f dB)", g28);
        CHECK(fabs(g10) < 2.5, "وضوح: 10kHz سليم (%.1f dB)", g10);
        // وضع 2: قطع الدمدمة HPF220
        double h80 = gain_db(2, sr, 80, 0.1), h220 = gain_db(2, sr, 220, 0.1), h1k = gain_db(2, sr, 1000, 0.1);
        CHECK(h80 < -14, "دمدمة: 80Hz مقطوع (%.1f dB)", h80);
        CHECK(h220 > -4 && h220 < -2, "دمدمة: 220Hz عند ~-3dB (%.1f dB)", h220);
        CHECK(fabs(h1k) < 0.5, "دمدمة: 1kHz سليم (%.1f dB)", h1k);
        // وضع 3: تنعيم LPF5k
        double l1k = gain_db(3, sr, 1000, 0.1), l5k = gain_db(3, sr, 5000, 0.1), l10k = gain_db(3, sr, 10000, 0.1);
        CHECK(fabs(l1k) < 0.5, "تنعيم: 1kHz سليم (%.1f dB)", l1k);
        CHECK(l5k > -4 && l5k < -2, "تنعيم: 5kHz عند ~-3dB (%.1f dB)", l5k);
        CHECK(l10k < -9, "تنعيم: 10kHz مخفَّض (%.1f dB)", l10k);
        // وضع 4: باص
        double b50 = gain_db(4, sr, 50, 0.1), b1k = gain_db(4, sr, 1000, 0.1), b8k = gain_db(4, sr, 8000, 0.1);
        CHECK(b50 > 4.0 && b50 < 6.0, "باص: 50Hz مرفوع ~+5 (%.1f dB)", b50);
        CHECK(fabs(b1k) < 1.0 && fabs(b8k) < 0.5, "باص: 1k/8k سليمة (%.1f / %.1f dB)", b1k, b8k);
        // OFF = لا تغيير إطلاقاً
        double o = gain_db(0, sr, 1000, 0.1);
        CHECK(fabs(o) < 1e-6, "OFF: بلا تغيير (%.6f dB)", o);
    }

    printf("== 2) مسار int16 ≈ مسار float، وستيريو مُشبَك بقنوات مستقلة\n");
    {
        int sr = 48000, n = sr; AKEQ a, b; AKEQSetup(&a, 1, sr); AKEQSetup(&b, 1, sr);
        float *xf = malloc(n * 4); int16_t *xi = malloc(n * 2);
        for (int i = 0; i < n; i++) { double v = 0.3 * sin(2 * M_PI * 2800.0 * i / sr); xf[i] = (float)v; xi[i] = (int16_t)lrint(v * 32768.0); }
        AKEQRunF32(&a, 0, xf, n, 1); AKEQRunI16(&b, 0, xi, n, 1);
        double maxd = 0; for (int i = sr / 2; i < n; i++) { double d = fabs(xf[i] - xi[i] / 32768.0); if (d > maxd) maxd = d; }
        CHECK(maxd < 0.002, "أقصى فرق int16 مقابل float = %.5f", maxd);
        // ستيريو: اليسار نغمة، اليمين صمت → اليمين يبقى صمتاً
        float *st = calloc(n * 2, 4); AKEQ c; AKEQSetup(&c, 1, sr);
        for (int i = 0; i < n; i++) st[i * 2] = (float)(0.3 * sin(2 * M_PI * 1000.0 * i / sr));
        AKEQRunF32(&c, 0, st + 0, n, 2); AKEQRunF32(&c, 1, st + 1, n, 2);
        double rmax = 0, lmax = 0; for (int i = 0; i < n; i++) { if (fabs(st[i*2+1]) > rmax) rmax = fabs(st[i*2+1]); if (fabs(st[i*2]) > lmax) lmax = fabs(st[i*2]); }
        CHECK(rmax == 0.0 && lmax > 0.1, "قناتان مستقلتان (يمين=%.6f ، يسار=%.3f)", rmax, lmax);
        free(xf); free(xi); free(st);
    }

    printf("== 3) استقرار: ضجيج عالٍ 30 ثانية + تبديل الأوضاع بلا NaN/انفجار\n");
    {
        int sr = 48000; AKEQ e; int bad = 0; double peakv = 0;
        for (int m = 0; m < 30; m++) {
            if (m % 3 == 0) AKEQSetup(&e, 1 + (m / 3) % 4, sr);
            float buf[480]; for (int i = 0; i < 480; i++) buf[i] = rnd() * 0.95f;
            for (int f = 0; f < 100; f++) { for (int i = 0; i < 480; i++) buf[i] = rnd() * 0.95f; AKEQRunF32(&e, 0, buf, 480, 1);
                for (int i = 0; i < 480; i++) { if (!isfinite(buf[i])) bad++; if (fabs(buf[i]) > peakv) peakv = fabs(buf[i]); } }
        }
        CHECK(bad == 0, "لا قيم غير منتهية");
        CHECK(peakv < 1.0, "الخرج لا يتجاوز 1.0 (أقصى %.4f)", peakv);
        // صمت بعد الضجيج: لا ينتج denormals/ثبات DC
        float z[480]; for (int f = 0; f < 200; f++) { memset(z, 0, sizeof z); AKEQRunF32(&e, 0, z, 480, 1); }
        CHECK(fabsf(z[479]) < 1e-6f, "يعود للصمت بعد توقف الإشارة (%.3g)", z[479]);
    }

    printf("== 4) الارتباط المتقاطع: تقدير التأخير\n");
    {
        int srOut = 48000, srIn = 44100;             // معدّلان مختلفان عمداً (مخرج/مدخل)
        int nOut = (int)(srOut * 0.12), nIn = (int)(srIn * 0.12);
        float *stimOut = malloc(nOut * 4), *stimIn = malloc(nIn * 4);
        AKChirp(stimOut, nOut, srOut, 400, 5000, 0.5); AKChirp(stimIn, nIn, srIn, 400, 5000, 1.0);
        double trueDelays[4] = {0.0371, 0.1374, 0.2468, 0.5013};
        double noiseAmp[4] = {0.0, 0.2, 0.5, 0.8};
        for (int t = 0; t < 4; t++) {
            int capN = (int)(srIn * 1.2); float *cap = calloc(capN, 4);
            int off = (int)lround(trueDelays[t] * srIn);
            for (int i = 0; i < nOut; i++) {          // الصدى = إشارة المخرج بعد إعادة أخذ عيّنات بسيطة إلى معدل المدخل
                double tt = (double)i / srOut; int j = off + (int)lround(tt * srIn);
                if (j < capN) cap[j] += 0.3f * stimOut[i];
            }
            for (int i = 0; i < capN; i++) cap[i] += noiseAmp[t] * 0.1f * rnd();
            // صدى ثانٍ أضعف (انعكاس) بعد 12ms
            int off2 = off + (int)(0.012 * srIn);
            for (int i = 0; i < nIn; i++) if (off2 + i < capN) cap[off2 + i] += 0.08f * stimIn[i] * 0.3f;
            int k = (int)lround(srIn / 12000.0); if (k < 1) k = 1;
            float *rd = malloc(nIn * 4), *cd = malloc(capN * 4);
            int rn = AKDecimate(stimIn, nIn, k, rd), cn = AKDecimate(cap, capN, k, cd);
            float peak, frac; int lag = AKXCorrPeak(rd, rn, cd, cn, cn - rn, &peak, &frac);
            double est = ((double)lag + frac) * k / srIn;   // ثوانٍ
            // إزاحة القمة لـ chirp النافذة: تعويض صفر لأن المرجع مبدؤه نفس مبدأ الإشارة
            double err_ms = (est - trueDelays[t]) * 1000.0;
            CHECK(lag >= 0 && fabs(err_ms) < 0.35, "تأخير حقيقي %.1fms → مقدّر %.2fms (خطأ %.2fms) ارتباط=%.2f ضجيج=%.1f", trueDelays[t]*1000, est*1000, err_ms, peak, noiseAmp[t]);
            free(cap); free(rd); free(cd);
        }
        // لا إشارة (ضجيج فقط) → ارتباط منخفض، يُفسَّر «المايك ما سمع السماعة»
        int capN = (int)(srIn * 1.2); float *cap = malloc(capN * 4); for (int i = 0; i < capN; i++) cap[i] = 0.05f * rnd();
        int k = (int)lround(srIn / 12000.0); float *rd = malloc(nIn * 4), *cd = malloc(capN * 4);
        int rn = AKDecimate(stimIn, nIn, k, rd), cn = AKDecimate(cap, capN, k, cd);
        float peak, frac; AKXCorrPeak(rd, rn, cd, cn, cn - rn, &peak, &frac);
        CHECK(peak < 0.2f, "ضجيج فقط → ارتباط منخفض (%.3f)", peak);
        // صمت تام: لا يفشل ولا ينهار
        memset(cap, 0, capN * 4); cn = AKDecimate(cap, capN, k, cd);
        int lag = AKXCorrPeak(rd, rn, cd, cn, cn - rn, &peak, &frac);
        CHECK(lag >= 0 && peak == 0.0f, "صمت تام → ارتباط 0 بلا انهيار (lag=%d peak=%.3f)", lag, peak);
        // مدخلات غير صالحة
        CHECK(AKXCorrPeak(NULL, 0, cap, capN, 10, &peak, &frac) == -1, "مدخلات غير صالحة تُرفض");
    }

    printf("== 5) مازج القنوات (يسار/يمين/مونو)\n");
    {
        int n = 1000; float *st = malloc(n * 2 * 4);
        for (int m = 1; m <= 3; m++) {
            for (int i = 0; i < n; i++) { st[i*2] = 0.6f; st[i*2+1] = -0.2f; }       // مُشبَك
            AKStereoF32(m, st, st + 1, n, 2);
            float l = st[10*2], r = st[10*2+1];
            int ok = (m == 1) ? (fabsf(l - 0.2f) < 1e-6 && r == 0) : (m == 2) ? (l == 0 && fabsf(r - 0.2f) < 1e-6) : (fabsf(l - 0.2f) < 1e-6 && fabsf(r - 0.2f) < 1e-6);
            CHECK(ok, "وضع %d مُشبَك: L=%.2f R=%.2f", m, l, r);
        }
        float *L = malloc(n * 4), *R = malloc(n * 4);
        for (int i = 0; i < n; i++) { L[i] = 0.6f; R[i] = -0.2f; }
        AKStereoF32(3, L, R, n, 1); CHECK(fabsf(L[5] - 0.2f) < 1e-6 && fabsf(R[5] - 0.2f) < 1e-6, "مونو منفصل: L=%.2f R=%.2f", L[5], R[5]);
        int16_t *Li = malloc(n * 2), *Ri = malloc(n * 2);
        for (int i = 0; i < n; i++) { Li[i] = 20000; Ri[i] = -6000; }
        AKStereoI16(1, Li, Ri, n, 1); CHECK(Li[5] == 7000 && Ri[5] == 0, "int16 يسار: L=%d R=%d", Li[5], Ri[5]);
        for (int i = 0; i < n; i++) { Li[i] = 32767; Ri[i] = 32767; }
        AKStereoI16(3, Li, Ri, n, 1); CHECK(Li[5] == 32767 && Ri[5] == 32767, "int16 بلا فيض عند القمة");
        for (int i = 0; i < n; i++) { L[i] = 0.5f; R[i] = 0.5f; }
        AKStereoF32(0, L, R, n, 1); CHECK(L[5] == 0.5f && R[5] == 0.5f, "الوضع 0 لا يغيّر شيئاً");
        free(st); free(L); free(R); free(Li); free(Ri);
    }
    printf("\n%s (%d فشل)\n", fails ? "FAILED" : "ALL PASSED", fails);
    return fails ? 1 : 0;
}
