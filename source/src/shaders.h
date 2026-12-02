// 領域切り抜き for AviUtl2 - ピクセルシェーダーのソース (HLSL)
// 最初に使うときに d3dcompiler_47.dll で ps_5_0 にコンパイルする。
// ※ソースは ASCII だけにする (コメントも英語)。
#pragma once

namespace ac {

// Separable Gaussian blur of the mask (one direction per pass).
// t0 : source mask (value in .r). Outside the texture counts as 0. The kernel is normalised over its full width.
inline const char kBlurShader[] = R"HLSL(
Texture2D<float4> src : register(t0);
cbuffer Params : register(b0) {
	int radius;
	float sigma;
	int dirX;
	int dirY;
	int width;
	int height;
	float pad0;
	float pad1;
};
float4 psmain(float4 pos : SV_Position) : SV_Target {
	int2 p = int2(pos.xy);
	float inv = 1.0 / (2.0 * sigma * sigma);
	float acc = 0.0;
	float wsum = 0.0;
	[loop] for (int i = -radius; i <= radius; i++) {
		float k = exp(-(float)(i * i) * inv);
		wsum += k;
		int2 q = p + int2(dirX, dirY) * i;
		if (q.x >= 0 && q.y >= 0 && q.x < width && q.y < height) {
			acc += k * src.Load(int3(q, 0)).r;
		}
	}
	float v = acc / max(wsum, 1e-20);
	return float4(v, v, v, 1.0);
}
)HLSL";

// Erase: multiply the object's alpha by (1 - e). Used with the MASK blend state (alpha only).
// For each object pixel, the mask texel coordinate is q = rowX/rowY . (pos.x, pos.y, 1).
// m = bilinear(mask, q) (outside = 0), s = saturate(m * scale + offset), e = strength * (invert ? 1 - s : s).
inline const char kApplyShader[] = R"HLSL(
Texture2D<float4> maskTex : register(t0);
cbuffer Params : register(b0) {
	float4 rowX;
	float4 rowY;
	float4 shape;
	int maskW;
	int maskH;
	int hasMask;
	int pad0;
};
float tap(int2 q) {
	if (q.x < 0 || q.y < 0 || q.x >= maskW || q.y >= maskH) {
		return 0.0;
	}
	return maskTex.Load(int3(q, 0)).r;
}
float4 psmain(float4 pos : SV_Position) : SV_Target {
	float v = 0.0;
	if (hasMask != 0) {
		float qx = rowX.x * pos.x + rowX.y * pos.y + rowX.z - 0.5;
		float qy = rowY.x * pos.x + rowY.y * pos.y + rowY.z - 0.5;
		float fx = floor(qx);
		float fy = floor(qy);
		float tx = qx - fx;
		float ty = qy - fy;
		int2 i0 = int2((int)fx, (int)fy);
		float a = lerp(tap(i0), tap(i0 + int2(1, 0)), tx);
		float b = lerp(tap(i0 + int2(0, 1)), tap(i0 + int2(1, 1)), tx);
		v = lerp(a, b, ty);
	}
	float s = saturate(v * shape.x + shape.y);
	float e = shape.z * (shape.w > 0.5 ? 1.0 - s : s);
	float k = saturate(1.0 - e);
	return float4(k, k, k, k);
}
)HLSL";

// Constant buffers (must match the HLSL above; 16-byte multiples)
struct BlurParams {
	int radius;
	float sigma;
	int dirX, dirY;
	int width, height;
	float pad0, pad1;
};
struct ApplyParams {
	float rowX[4];
	float rowY[4];
	float shape[4];  // scale, offset, strength, invert
	int maskW, maskH, hasMask, pad0;
};
static_assert(sizeof(BlurParams) == 32, "BlurParams");
static_assert(sizeof(ApplyParams) == 64, "ApplyParams");

}  // namespace ac
