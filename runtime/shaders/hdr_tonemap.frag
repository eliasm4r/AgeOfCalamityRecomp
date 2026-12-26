#version 450
// The game's tonemap pass for HDR output (runtime/vk_hdr.c vk_hdr_shader_swap puts it in place of the translated shader
// when ACR_HDR=1). The same picture as the game's: exposure, colour fringe, light shafts, vignette, the grading table
// (a 32x32x32 LUT read at ALEXA LogC coordinates, which holds the film curve: grey 0.7 gives 0.48, 5 and more give 1) and
// the second table. The table ends at 1, so what is brighter than white is lost there. Here a colour brighter than PIVOT
// is multiplied by the ratio of a straight line, with the table's own slope at PIVOT, to the table's grey: up to PIVOT
// the picture is the game's, above it the lights keep going, in every grade. The largest channel rolls off to the
// display's peak. The output is relative to the HUD's white (1.0), which the present maps to ACR_HDR_UI_NITS.
// Bindings: vk_hdr.c rewrites them to the game's from the names in the original.
layout(location = 0) in vec4 at;
layout(location = 0) out vec4 color;

layout(set = 0, binding = 0, std140) uniform SupportBuffer {
    vec4 pad[90];
    vec4 hdr;   // byte 1440 (vk_exec_draw.c support_fill): game white / HUD white, peak / game white (1: SDR)
} support_buffer;
layout(set = 0, binding = 1) uniform sampler2D exposure_tex;   // fp_t_tcb_C
layout(set = 0, binding = 2) uniform sampler2D scene;          // fp_t_tcb_8
layout(set = 0, binding = 3) uniform sampler2D shafts;         // fp_t_tcb_A
layout(set = 0, binding = 4) uniform sampler3D grade;          // fp_t_tcb_E
layout(set = 0, binding = 5) uniform sampler3D grade2;         // fp_t_tcb_10
layout(set = 0, binding = 6, std140) uniform C1 { vec4 v[4096]; } c1;   // the shader's constants
layout(set = 0, binding = 7, std140) uniform C5 { vec4 v[4096]; } c5;   // the pass's parameters

const float PIVOT = 0.7;

float luma(vec3 c) { return c.r * 0.222014993 + c.g * c1.v[12].x + c.b * c1.v[12].y; }

vec3 graded(vec3 c) {
    return textureLod(grade, clamp(log2(c * c1.v[12].z + 0.0479959995) * c1.v[12].w + 0.386036009, 0.0, 1.0), 0.0).rgb;
}

float grey(float x) { return luma(graded(vec3(x))); }

void main() {
    vec2 uv = at.xy * c5.v[11].zw + c5.v[11].xy;
    float exposure = c5.v[1].z < 0.0 ? texelFetch(exposure_tex, ivec2(0), 0).x : c5.v[1].z > 0.0 ? c5.v[1].z : 1.0;
    vec3 c = textureLod(scene, uv, 0.0).rgb;

    if (c5.v[3].x > 0.0) {   // colour fringe towards the corners: 3 to 16 reads weighted by a spectrum of three colours
        vec2 d = uv * 2.0 - 1.0, far = d * dot(d, d) * c5.v[3].x;
        int row = int(max(c5.v[3].y, 0.0)), n = clamp(int(length(far * 0.5 * c5.v[0].xy)), 3, 16);
        vec3 sum = vec3(0.0), all = vec3(0.0);
        for (int i = 0; i < n; i++) {
            float t = float(i) / float(n);
            vec3 w = t < 0.5 ? mix(c1.v[row].rgb, c1.v[row + 1].rgb, t * 2.0)
                             : mix(c1.v[row + 1].rgb, c1.v[row + 2].rgb, t * 2.0 - 1.0);
            sum += textureLod(scene, uv - far * t, 0.0).rgb * w, all += w;
        }
        c = sum / all;
    }
    c *= exposure;
    if (c5.v[2].z > 0.0) {   // light shafts, while the sun's place in the picture is bright
        vec3 sun = textureLod(scene, c5.v[2].xy, 0.0).rgb * exposure;
        if (luma(sun) > c5.v[3].w) c += sun * textureLod(shafts, uv, 0.0).rgb * c5.v[3].z;
    }
    if (c5.v[5].w > 0.0) {   // vignette
        vec2 d = (uv - 0.5) * vec2(c5.v[1].x, 1.0);
        float r = length(d), t = r > c5.v[5].y ? clamp(1.0 - (r - c5.v[5].y) * c5.v[5].z, 0.0, 1.0) : 1.0;
        float k = t > 0.0 ? c5.v[5].x / (r * r + c5.v[5].x) : 1.0;
        c *= 1.0 + (t * k * k - 1.0) * c5.v[5].w;
    }

    vec3 o = graded(c);
    if (c5.v[1].y > 0.0) o = mix(o, textureLod(grade2, pow(clamp(o, 0.0, 1.0), vec3(0.454545438)), 0.0).rgb, c5.v[1].y);

    float peak = support_buffer.hdr.y;
    if (peak > 1.0) {
        float x = luma(c);
        if (x > PIVOT) {
            const float S = 1.35;   // a step of the table
            float slope = max((grey(PIVOT * S) - grey(PIVOT / S)) / (PIVOT * (S - 1.0 / S)), 0.0);
            o *= max((grey(PIVOT) + slope * (x - PIVOT)) / max(grey(x), 1e-4), 1.0);
        }
        float top = max(o.r, max(o.g, o.b)), knee = 0.5 * peak;   // roll-off from half the peak to the peak
        if (top > knee) o *= (knee + (peak - knee) * (1.0 - exp((knee - top) / (peak - knee)))) / top;
    }
    if (c5.v[7].x != 1.0) o = pow(abs(o), vec3(c5.v[7].x));
    color = vec4(o * c5.v[8].z * support_buffer.hdr.x, 1.0);
}
