/* SPDX-License-Identifier: GPL-3.0-only */
/* La crete atteinte dans le filtre d'EAS par un echantillon 8 bits (tools/sf2_to_eas.py, filter_scale) : les memes
 * coefficients que le moteur (WT_SetFilterCoeffs de app/dsp/eas/eas_filter.c, lie tel quel) et la meme recurrence
 * que WT_VoiceFilter, sur l'echantillon lu comme WT_Interpolate (interpolation lineaire de s8 << 8, boucle EAS).
 * WT_VoiceFilter ecrit z1 en EAS_I16 : depuis 0.5.1, au-dela de 32767 la sortie sature (ecretage ; avant, elle
 * repartait de l'autre cote). On rend ici le plus grand |z1| avant cette coupe ; la marge evite l'ecretage.
 *
 *   filtpeak DONNEES.s8 LOOPSTART LOOPEND NSORTIE < lignes « coupure resonance rapport »
 *   -> une ligne par entree : le plus grand |z1| (32767 = pleine echelle)
 * LOOPSTART = LOOPEND = 0 : sans boucle ; rapport : pas de lecture (echantillons source par echantillon moteur). */
#include <stdio.h>
#include <stdlib.h>
#include "eas_data.h"
#include "eas_wtengine.h"

#define FILTER_Q_MAX 30                  /* celui de eas_wtsynth.c */

void WT_SetFilterCoeffs(S_WT_INT_FRAME *pIntFrame, EAS_I32 cutoff, EAS_I32 resonance);
void EAS_Report(int severity, const char *fmt, ...) { (void)severity, (void)fmt; }   /* WT_VoiceFilter, non appele */

int main(int argc, char **argv)
{
    static signed char d[1 << 22];
    long n, ls, le, nout, i;
    long cutoff, res;
    double ratio;
    FILE *f;
    if (argc < 5 || !(f = fopen(argv[1], "rb"))) {
        fprintf(stderr, "usage: filtpeak DONNEES.s8 LOOPSTART LOOPEND NSORTIE\n");
        return 2;
    }
    n = (long)fread(d, 1, sizeof d - 2, f);
    fclose(f);
    ls = atol(argv[2]), le = atol(argv[3]), nout = atol(argv[4]);
    if (n < 2 || le > n || ls > le)
        return 2;
    while (scanf("%ld %ld %lf", &cutoff, &res, &ratio) == 3) {
        S_WT_INT_FRAME fr;
        EAS_I32 b1, b2, k, z1 = 0, z2 = 0, acc;
        long peak = 0;
        double pos = 0;
        if (res < 0)
            res = 0;
        if (res > FILTER_Q_MAX)
            res = FILTER_Q_MAX;
        WT_SetFilterCoeffs(&fr, (EAS_I32)cutoff, (EAS_I32)res);
        b1 = -fr.frame.b1;
        b2 = -fr.frame.b2 >> 1;
        k = fr.frame.k >> 1;
        for (i = 0; i < nout; i++) {
            long p = (long)pos;
            double fr_ = pos - (double)p;
            EAS_I32 s1, s2, x;
            if (le > ls) {                       /* WT_Interpolate : boucle data[ls-1 : le-1] */
                while (p + 1 >= le) {
                    p -= le - ls;
                    pos -= (double)(le - ls);
                }
            } else if (p + 1 >= n) {
                break;
            }
            s1 = (EAS_I32)d[p] * 256;
            s2 = (EAS_I32)d[p + 1] * 256;
            x = s1 + (EAS_I32)((s2 - s1) * fr_);
            acc = z1 * b1 + z2 * b2 + k * x;
            z2 = z1;
            z1 = acc >> 14;
            if (labs((long)z1) > peak)
                peak = labs((long)z1);
            pos += ratio;
        }
        printf("%ld\n", peak);
        fflush(stdout);
    }
    return 0;
}
