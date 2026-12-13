#include "videoShader.h"
#include <QScopeGuard>
#include <QString>
#include <d3dcompiler.h>
extern "C" {
#include <libavutil/frame.h>
}

void checkGraphics(qint32 result, const char *operation) {
    if (result < 0) throw QStringLiteral("%1 · 0x%2").arg(QString::fromLatin1(operation))
        .arg(quint32(result), 8, 16, QChar('0'));
}

void releaseGraphics(IUnknown *object) {
    if (object) object->Release();
}

videoLevels yuvLevels(const AVFrame &source, bool tenBit, int width, int height) {
    const bool full = source.color_range == AVCOL_RANGE_JPEG;
    const bool lowBits = source.format == AV_PIX_FMT_YUV420P10LE;
    const float unit = tenBit ? (lowBits ? 4.f : 256.f) / 65535.f : 1.f / 255.f;
    const float span = tenBit ? 1023.f / 4.f : 255.f;
    float kr = .299f, kb = .114f;
    if (source.colorspace == AVCOL_SPC_BT709) { kr = .2126f; kb = .0722f; }
    if (source.colorspace == AVCOL_SPC_BT2020_NCL) { kr = .2627f; kb = .0593f; }
    return {full ? 0.f : 16 * unit, 1.f / ((full ? span : 219) * unit),
            128 * unit, 1.f / ((full ? span : 224) * unit), kr, kb,
            float(source.width) / width, float(source.height) / height};
}

QByteArray videoShader(bool vertex, bool planar) {
    static constexpr char source[] = R"(
Texture2D<float> yPlane : register(t0);
#ifdef PLANAR
Texture2D<float> uPlane : register(t1);
Texture2D<float> vPlane : register(t2);
#else
Texture2D<float2> uvPlane : register(t1);
#endif
SamplerState linearClamp : register(s0);
cbuffer Parameters : register(b0) { float4 levels; float4 conversion; };
struct Vertex { float4 position : SV_Position; float2 uv : TEXCOORD0; };
Vertex vertexMain(uint id : SV_VertexID) {
    Vertex result;
    float2 p = float2((id << 1) & 2, id & 2);
    result.position = float4(p.x * 2 - 1, 1 - p.y * 2, 0, 1);
    result.uv = p;
    return result;
}
float4 pixelMain(Vertex input) : SV_Target {
    uint width, height;
    yPlane.GetDimensions(width, height);
    float2 halfTexel = 0.5 / float2(width, height);
    float2 uv = input.uv * conversion.zw;
    float2 yUv = clamp(uv, halfTexel, conversion.zw - halfTexel);
    float y = (yPlane.Sample(linearClamp, yUv) - levels.x) * levels.y;
#ifdef PLANAR
    float2 chroma = float2(uPlane.Sample(linearClamp, uv), vPlane.Sample(linearClamp, uv));
#else
    uvPlane.GetDimensions(width, height);
    halfTexel = 0.5 / float2(width, height);
    float2 chroma = uvPlane.Sample(linearClamp, clamp(uv, halfTexel, conversion.zw - halfTexel));
#endif
    float2 c = (chroma - levels.z) * levels.w;
    float kr = conversion.x, kb = conversion.y;
    float r = y + 2 * (1 - kr) * c.y;
    float b = y + 2 * (1 - kb) * c.x;
    float g = (y - kr * r - kb * b) / (1 - kr - kb);
    return float4(r, g, b, 1);
}
)";
    const D3D_SHADER_MACRO macros[] = {{"PLANAR","1"}, {nullptr, nullptr}};
    ID3DBlob *code = nullptr, *error = nullptr;
    const auto cleanup = qScopeGuard([&] { releaseGraphics(code); releaseGraphics(error); });
    const HRESULT hr = D3DCompile(source, sizeof(source)-1, "videoSdr", planar ? macros : nullptr,
                                  nullptr, vertex ? "vertexMain" : "pixelMain", vertex ? "vs_5_0" : "ps_5_0",
                                  D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &error);
    if (FAILED(hr) && error) throw QString::fromUtf8(static_cast<const char *>(error->GetBufferPointer()),
                                                     error->GetBufferSize());
    checkGraphics(hr, "D3DCompile");
    return QByteArray(static_cast<const char *>(code->GetBufferPointer()), code->GetBufferSize());
}
