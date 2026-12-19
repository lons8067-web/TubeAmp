#pragma once
// Schematic-based amp models (no JUCE dependency, header only).
//
//  * Marshall Super Lead / 1959 Plexi : component values from the annotated preamp schematic
//  * Mesa/Boogie Dual Rectifier (Red) : component values from the RF-1F preamp schematic
//
// What is modelled from the schematics:
//   - 12AX7 gain stages: plate load + cathode resistor + cathode bypass cap -> real gain and
//     the low-frequency shelf that a bypass cap creates (the "tight" low end)
//   - gain pot with bright cap, interstage dividers, coupling caps, Miller low-passes
//   - the real TMB tone stack (treble/bass/mid pots, slope resistor, 3 caps)
//   - power amp saturation with rectifier sag (Mesa "Bold/Spongy")
// What is approximated: triode clipping curve, power tubes / output transformer, presence NFB.

#include <cmath>
#include <algorithm>

namespace ampmodels
{
    constexpr double kPi = 3.14159265358979323846;

    // ---------------------------------------------------------------------------------------
    // First order filter H(s) = (n1*s + n0) / (s + wp), bilinear transform, 2 channels
    struct FirstOrder
    {
        double b0 = 1.0, b1 = 0.0, a1 = 0.0;
        double z[2] { 0.0, 0.0 };

        void set (double n1, double n0, double wp, double fs)
        {
            const double c = 2.0 * fs;
            const double den = c + wp;
            b0 = (n1 * c + n0) / den;
            b1 = (n0 - n1 * c) / den;
            a1 = (wp - c) / den;
        }
        void setGain (double k) { b0 = k; b1 = 0.0; a1 = 0.0; }
        void setHighPass (double hz, double fs) { set (1.0, 0.0, 2.0 * kPi * hz, fs); }
        void reset() { z[0] = z[1] = 0.0; }

        inline float tick (int ch, float x)
        {
            const double y = b0 * x + z[ch];
            z[ch] = b1 * x - a1 * y;
            return (float) y;
        }
    };

    // Second order Butterworth low-pass (RBJ), 2 channels
    struct LowPass2
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
        double z1[2] { 0.0, 0.0 }, z2[2] { 0.0, 0.0 };

        void set (double hz, double fs)
        {
            hz = std::min (hz, fs * 0.45);
            const double w = 2.0 * kPi * hz / fs;
            const double cw = std::cos (w), alpha = std::sin (w) / (2.0 * 0.7071067811865476);
            const double a0 = 1.0 + alpha;
            b0 = (1.0 - cw) * 0.5 / a0;
            b1 = (1.0 - cw) / a0;
            b2 = b0;
            a1 = -2.0 * cw / a0;
            a2 = (1.0 - alpha) / a0;
        }
        void reset() { z1[0] = z1[1] = z2[0] = z2[1] = 0.0; }

        inline float tick (int ch, float x)
        {
            const double y = b0 * x + z1[ch];
            z1[ch] = b1 * x - a1 * y + z2[ch];
            z2[ch] = b2 * x - a2 * y;
            return (float) y;
        }
    };

    // ---------------------------------------------------------------------------------------
    // TMB (treble / bass / mid) tone stack, third order, solved from the circuit:
    //   Vin -C1- top of treble pot R1 (wiper = output), bottom of R1 -> bass pot R2 -> mid pot R3 -> gnd
    //   Vin -R4- node S ;  S -C2- (R1/R2 junction) ;  S -C3- wiper of the mid pot
    struct TmbComponents
    {
        double r1, r2, r3, r4;   // treble pot, bass pot, mid pot, slope resistor (ohms)
        double c1, c2, c3;       // treble cap, bass cap, mid cap (farads)
    };

    struct TmbStack
    {
        double nb[4] { 1, 0, 0, 0 };
        double na[4] { 1, 0, 0, 0 };
        double z[2][3] {};

        // t, l, m = pot positions 0..1 (l already includes the audio taper of the bass pot)
        void set (double fs, double t, double l, double m, const TmbComponents& k)
        {
            t = std::clamp (t, 0.001, 0.999);
            l = std::clamp (l, 0.001, 0.999);
            m = std::clamp (m, 0.001, 0.999);
            const double R1 = k.r1, R2 = k.r2, R3 = k.r3, R4 = k.r4;
            const double C1 = k.c1, C2 = k.c2, C3 = k.c3;

            // Analog coefficients (generated from the nodal equations of the circuit)
            const double x0 = C1*R1;
            const double x1 = t*x0;
            const double x2 = C1*R3;
            const double x3 = C2*R3;
            const double x4 = R2*l;
            const double x5 = C1*x4;
            const double x6 = C2*x4;
            const double x7 = C3*m;
            const double x8 = R3*x7 + x2 + x3 + x5 + x6;
            const double x9 = C2*R4;
            const double x10 = C3*R4;
            const double x11 = R1*x2;
            const double x12 = R3*R3;
            const double x13 = x12*x7;
            const double x14 = m*m*x12;
            const double x15 = C3*x14;
            const double x16 = x4*x7;
            const double x17 = C1*x13 - C1*x15 + C2*x11 + C2*x13 - C2*x15 + x0*x6 + x10*x2 + x10*x5
                             + x11*x7 + x16*x2 + x16*x3 + x2*x9 + x5*x9;
            const double x18 = R1*R4;
            const double x19 = R3*x18;
            const double x20 = t*x19;
            const double x21 = x18*x4;
            const double x22 = m*x12;
            const double x23 = R3*m*x4;
            const double x24 = -R1*x14 + R1*x22 + R1*x23 - R4*x14 + R4*x22 + R4*x23;
            const double x25 = C1*C2*C3;
            const double x26 = x10*x3;
            const double b1 = x1 + x8;
            const double b2 = x1*x10 + x1*x9 + x17;
            const double b3 = x25*(-m*x20 + t*x21 + x20 + x24);
            const double a1 = x0 + x10 + x8 + x9;
            const double a2 = C3*x4*x9 - m*x26 + x0*x10 + x0*x9 + x17 + x26;
            const double a3 = x25*(-m*x19 + x19 + x21 + x24);

            // Bilinear transform with pre-warping at 1 kHz
            const double w0 = 2.0 * kPi * 1000.0;
            const double c = w0 / std::tan (w0 / (2.0 * fs));

            // polynomials in x = z^-1
            const double P0[4] { 1,  3,  3,  1 };   // (1+x)^3
            const double P1[4] { 1,  1, -1, -1 };   // (1-x)(1+x)^2
            const double P2[4] { 1, -1, -1,  1 };   // (1-x)^2(1+x)
            const double P3[4] { 1, -3,  3, -1 };   // (1-x)^3

            double num[4], den[4];
            for (int i = 0; i < 4; ++i)
            {
                num[i] = b1 * c * P1[i] + b2 * c * c * P2[i] + b3 * c * c * c * P3[i];
                den[i] = P0[i] + a1 * c * P1[i] + a2 * c * c * P2[i] + a3 * c * c * c * P3[i];
            }
            const double inv = 1.0 / den[0];
            for (int i = 0; i < 4; ++i) { nb[i] = num[i] * inv; na[i] = den[i] * inv; }
        }

        void reset() { for (auto& ch : z) ch[0] = ch[1] = ch[2] = 0.0; }

        inline float tick (int ch, float x)
        {
            const double y = nb[0] * x + z[ch][0];
            z[ch][0] = nb[1] * x - na[1] * y + z[ch][1];
            z[ch][1] = nb[2] * x - na[2] * y + z[ch][2];
            z[ch][2] = nb[3] * x - na[3] * y;
            return (float) y;
        }

        // magnitude of the digital filter at a frequency (for tests)
        double magnitudeAt (double hz, double fs) const
        {
            const double w = 2.0 * kPi * hz / fs;
            double nr = 0, ni = 0, dr = 0, di = 0;
            for (int i = 0; i < 4; ++i)
            {
                nr += nb[i] * std::cos (w * i);  ni -= nb[i] * std::sin (w * i);
                dr += na[i] * std::cos (w * i);  di -= na[i] * std::sin (w * i);
            }
            return std::sqrt ((nr * nr + ni * ni) / (dr * dr + di * di));
        }
    };

    // ---------------------------------------------------------------------------------------
    // Voicings. Index 1 = Marshall Plexi, 2 = Mesa Dual Rectifier (Red channel).
    struct Voicing
    {
        int    stages;                 // number of 12AX7 gain stages before the tone stack
        double rl[3], rk[3], cb[3];    // plate load, cathode resistor, cathode bypass cap (0 = none)
        double vs[3], bias[3];         // plate swing limit (V) and clipping asymmetry
        double couplingHz;             // coupling cap high-pass after stage 1
        double potR, brightC, srcR;    // gain pot, bright cap across its upper leg, source resistance before the pot
        double att1, att2;             // fixed attenuation after the pot / before stage 3
        double lp1Hz, lp2Hz;           // Miller / grid low-pass before stage 2 and 3
        double tightHz;                // input high-pass
        TmbComponents stack;           // tone stack components
        double stackMakeupDb;          // restores level after the passive tone stack
        double presenceHz;             // presence (negative feedback) shelf
        double powerDrive;             // power amp saturation
    };

    inline const Voicing& getVoicing (int model)
    {
        static const Voicing plexi =
        {
            2,
            { 100e3, 100e3, 0 }, { 2.7e3, 1.0e3, 0 }, { 0.68e-6, 0.0, 0 },
            { 50.0, 50.0, 50.0 }, { 0.15, 0.10, 0.0 },
            100.0, 1.0e6, 470e-12, 40e3,
            0.8, 1.0,
            6500.0, 6500.0,
            70.0,
            { 250e3, 1.0e6, 25e3, 33e3, 470e-12, 22e-9, 22e-9 },
            2.0,
            3500.0, 3.0
        };

        static const Voicing mesa =
        {
            3,
            { 220e3, 100e3, 220e3 }, { 1.8e3, 1.8e3, 1.8e3 }, { 1e-6, 1e-6, 1e-6 },
            { 60.0, 50.0, 60.0 }, { 0.25, 0.12, 0.05 },
            20.0, 1.0e6, 1e-9, 680e3,
            0.8, 0.6,
            4000.0, 5400.0,
            90.0,
            { 250e3, 1.0e6, 25e3, 47e3, 680e-12, 22e-9, 22e-9 },
            2.0,
            5000.0, 1.4
        };

        return model == 2 ? mesa : plexi;
    }

    // ---------------------------------------------------------------------------------------
    // 12AX7 preamp (stages 1..3). Runs at the oversampled rate, one channel buffer at a time.
    class TriodePreamp
    {
    public:
        static constexpr double mu = 100.0;     // 12AX7
        static constexpr double rp = 62.5e3;

        void prepare (double oversampledRate)
        {
            fs = oversampledRate;
            reset();
        }

        void reset()
        {
            for (auto& f : cath) f.reset();
            coupling.reset(); bright.reset(); lp1.reset(); lp2.reset();
        }

        // gainKnob 0..10 (the volume / gain pot)
        void setup (int model, double gainKnob)
        {
            v = &getVoicing (model);

            for (int i = 0; i < v->stages; ++i)
            {
                const double rlp = rp + v->rl[i];
                const double aHf = mu * v->rl[i] / rlp;
                if (v->cb[i] > 0.0)
                {
                    const double wz = 1.0 / (v->rk[i] * v->cb[i]);
                    const double wp = wz * (rlp + (mu + 1.0) * v->rk[i]) / rlp;
                    cath[i].set (aHf, aHf * wz, wp, fs);
                }
                else
                {
                    cath[i].setGain (mu * v->rl[i] / (rlp + (mu + 1.0) * v->rk[i]));
                }
            }

            coupling.setHighPass (v->couplingHz, fs);

            // Gain pot (audio taper) with bright cap across its upper leg, fed from a source
            // resistance Rs:  H(s) = R2 (1 + s R1 C) / [ (Rs+R1+R2) + s R1 C (Rs+R2) ]
            const double p = std::clamp (gainKnob / 10.0, 0.0, 1.0);
            const double taper = std::clamp (p * p, 0.002, 0.999);
            const double r2 = v->potR * taper, r1 = v->potR - r2, rs = v->srcR;
            const double n1 = r2 / (rs + r2);
            const double wz = 1.0 / (r1 * v->brightC);
            const double wp = (rs + r1 + r2) / (r1 * v->brightC * (rs + r2));
            bright.set (n1, n1 * wz, wp, fs);

            lp1.set (v->lp1Hz, fs);
            lp2.set (v->lp2Hz, fs);
        }

        // data = oversampled samples of one channel (volts, input level ~ 0.1 .. 1)
        void process (int ch, float* data, int n)
        {
            if (v == nullptr) return;

            for (int i = 0; i < n; ++i)
                data[i] = stage (0, ch, data[i]);
            for (int i = 0; i < n; ++i)
            {
                float y = coupling.tick (ch, data[i]);
                y = bright.tick (ch, y);
                data[i] = lp1.tick (ch, y * (float) v->att1);
            }
            for (int i = 0; i < n; ++i)
                data[i] = stage (1, ch, data[i]);

            if (v->stages == 3)
            {
                for (int i = 0; i < n; ++i)
                    data[i] = lp2.tick (ch, data[i] * (float) v->att2);
                for (int i = 0; i < n; ++i)
                    data[i] = stage (2, ch, data[i]);
            }

            const float norm = (float) (1.0 / v->vs[v->stages - 1]);
            for (int i = 0; i < n; ++i)
                data[i] *= norm;
        }

    private:
        inline float stage (int k, int ch, float vg)
        {
            // grid conduction limits the positive swing at the grid
            constexpr float gridMax = 1.5f;
            if (vg > 0.0f)
                vg = gridMax * std::tanh (vg / gridMax);

            const float x = cath[k].tick (ch, vg);          // gain + cathode bypass shelf
            const float vsw = (float) v->vs[k];
            const float b = (float) v->bias[k];
            return vsw * (std::tanh (x / vsw + b) - std::tanh (b));   // plate swing limit
        }

        double fs = 176400.0;
        const Voicing* v = nullptr;
        FirstOrder cath[3];
        FirstOrder coupling, bright;
        LowPass2 lp1, lp2;
    };

    // ---------------------------------------------------------------------------------------
    // Power amp: tube-like saturation with rectifier sag (0 = silicon "bold", >0 = tube "spongy")
    struct PowerAmp
    {
        float env[2] { 0.f, 0.f };
        float atk = 0.005f, rel = 0.0001f;

        void prepare (double fs)
        {
            atk = 1.0f - std::exp (-1.0f / (0.005f * (float) fs));
            rel = 1.0f - std::exp (-1.0f / (0.150f * (float) fs));
            env[0] = env[1] = 0.0f;
        }

        inline float tick (int ch, float x, float drive, float sag)
        {
            const float a = std::abs (x);
            env[ch] += (a > env[ch] ? atk : rel) * (a - env[ch]);
            const float g = 1.0f / (1.0f + sag * env[ch]);
            return std::tanh (x * drive * g) * 0.9f;
        }
    };
}
