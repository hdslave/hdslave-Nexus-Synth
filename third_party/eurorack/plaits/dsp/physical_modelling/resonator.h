// Copyright 2016 Emilie Gillet.
//
// Author: Emilie Gillet (emilie.o.gillet@gmail.com)
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
// 
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
// 
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.
// 
// See http://creativecommons.org/licenses/MIT/ for more information.
//
// -----------------------------------------------------------------------------
//
// Resonator, taken from Rings' code but with fixed position.

#ifndef PLAITS_DSP_PHYSICAL_MODELLING_RESONATOR_H_
#define PLAITS_DSP_PHYSICAL_MODELLING_RESONATOR_H_

#include "stmlib/dsp/filter.h"
#if defined(__arm__) && defined(__ARM_NEON) && !defined(NEXUS_NO_NEON)
#include <arm_neon.h>
#endif

namespace plaits {

const int kMaxNumModes = 24;
const int kModeBatchSize = 4;

// We render 4 modes simultaneously since there are enough registers to hold
// all state variables.
template<int batch_size>
class ResonatorSvf {
 public:
  ResonatorSvf() { }
  ~ResonatorSvf() { }
  
  void Init() {
    for (int i = 0; i < batch_size; ++i) {
      state_1_[i] = state_2_[i] = 0.0f;
    }
  }
  
  template<stmlib::FilterMode mode, bool add>
  void Process(
      const float* f,
      const float* q,
      const float* gain,
      const float* in,
      float* out,
      size_t size) {
    float g[batch_size];
    float r[batch_size];
    float r_plus_g[batch_size];
    float h[batch_size];
    float state_1[batch_size];
    float state_2[batch_size];
    float gains[batch_size];
    for (int i = 0; i < batch_size; ++i) {
      g[i] = stmlib::OnePole::tan<stmlib::FREQUENCY_FAST>(f[i]);
      r[i] = 1.0f / q[i];
      h[i] = 1.0f / (1.0f + r[i] * g[i] + g[i] * g[i]);
      r_plus_g[i] = r[i] + g[i];
      state_1[i] = state_1_[i];
      state_2[i] = state_2_[i];
      gains[i] = gain[i];
    }
    
#if defined(__arm__) && defined(__ARM_NEON) && !defined(NEXUS_NO_NEON)
    if constexpr (batch_size == 4) {
      uint32_t fpscr;
      asm volatile("vmrs %0, fpscr" : "=r"(fpscr));
      if ((fpscr & ((1u << 24) | (3u << 22))) == (1u << 24)) {
        const float32x4_t vg = vld1q_f32(g);
        const float32x4_t vrpg = vld1q_f32(r_plus_g);
        const float32x4_t vh = vld1q_f32(h);
        const float32x4_t vgain = vld1q_f32(gains);
        float32x4_t vs1 = vld1q_f32(state_1);
        float32x4_t vs2 = vld1q_f32(state_2);
        while (size--) {
          const float32x4_t vin = vdupq_n_f32(*in++);
          const float32x4_t hp = vmulq_f32(
              vsubq_f32(vsubq_f32(vin, vmulq_f32(vrpg, vs1)), vs2), vh);
          const float32x4_t g_hp = vmulq_f32(vg, hp);
          const float32x4_t bp = vaddq_f32(g_hp, vs1);
          vs1 = vaddq_f32(g_hp, bp);
          const float32x4_t g_bp = vmulq_f32(vg, bp);
          const float32x4_t lp = vaddq_f32(g_bp, vs2);
          vs2 = vaddq_f32(g_bp, lp);
          const float32x4_t prod = vmulq_f32(
              vgain, (mode == stmlib::FILTER_MODE_LOW_PASS) ? lp : bp);
          const float s_out = (((0.0f + vgetq_lane_f32(prod, 0)) +
                                vgetq_lane_f32(prod, 1)) +
                               vgetq_lane_f32(prod, 2)) +
                              vgetq_lane_f32(prod, 3);
          if (add) {
            *out++ += s_out;
          } else {
            *out++ = s_out;
          }
        }
        vst1q_f32(state_1_, vs1);
        vst1q_f32(state_2_, vs2);
        return;
      }
    }
#endif

    while (size--) {
      float s_in = *in++;
      float s_out = 0.0f;
      for (int i = 0; i < batch_size; ++i) {
        const float hp = (s_in - r_plus_g[i] * state_1[i] - state_2[i]) * h[i];
        const float bp = g[i] * hp + state_1[i];
        state_1[i] = g[i] * hp + bp;
        const float lp = g[i] * bp + state_2[i];
        state_2[i] = g[i] * bp + lp;
        s_out += gains[i] * ((mode == stmlib::FILTER_MODE_LOW_PASS) ? lp : bp);
      }
      if (add) {
        *out++ += s_out;
      } else {
        *out++ = s_out;
      }
    }
    for (int i = 0; i < batch_size; ++i) {
      state_1_[i] = state_1[i];
      state_2_[i] = state_2[i];
    }
  }
  
 private:
  float state_1_[batch_size];
  float state_2_[batch_size];
  
  DISALLOW_COPY_AND_ASSIGN(ResonatorSvf);
};

class Resonator {
 public:
  Resonator() { }
  ~Resonator() { }
  
  void Init(float position, int resolution);
  void Process(
      float f0,
      float structure,
      float brightness,
      float damping,
      const float* in,
      float* out,
      size_t size);
  
 private:
  int resolution_;
  
  float mode_amplitude_[kMaxNumModes];
  ResonatorSvf<kModeBatchSize> mode_filters_[kMaxNumModes / kModeBatchSize];
  
  DISALLOW_COPY_AND_ASSIGN(Resonator);
};

}  // namespace plaits

#endif  // PLAITS_DSP_PHYSICAL_MODELLING_RESONATOR_H_
