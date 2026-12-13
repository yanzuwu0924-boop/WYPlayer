#include "d3d11PlaneRenderer.h"
#include "cudaBridge.h"
#include "videoShader.h"
#include <d3d11.h>
#include <cstring>
extern "C" {
#include <libavutil/frame.h>
}

QSize videoPlanes::planeSize(int plane) const {
    return plane ? QSize((size.width()+1)/2, (size.height()+1)/2) : size;
}

void videoPlanes::create(ID3D11Device *device, const videoFrame &frame, bool dynamic) {
    const auto &source = *frame.surface;
    size = QSize(source.width, source.height);
    wide = frame.tenBit;
    planar = dynamic && source.format != AV_PIX_FMT_NV12 && source.format != AV_PIX_FMT_P010LE;
    for (int i = 0; i < (planar ? 3 : 2); ++i) {
        const auto extent = planeSize(i);
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = extent.width();
        desc.Height = extent.height();
        desc.ArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
        desc.Format = i && !planar ? (wide ? DXGI_FORMAT_R16G16_UNORM : DXGI_FORMAT_R8G8_UNORM)
                                   : (wide ? DXGI_FORMAT_R16_UNORM : DXGI_FORMAT_R8_UNORM);
        desc.Usage = dynamic ? D3D11_USAGE_DYNAMIC : D3D11_USAGE_DEFAULT;
        desc.CPUAccessFlags = dynamic ? D3D11_CPU_ACCESS_WRITE : 0;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        ID3D11Texture2D *texture = nullptr;
        checkGraphics(device->CreateTexture2D(&desc, nullptr, &texture), "D3D11 YUV plane");
        textures[i].reset(texture, releaseGraphics);
        ID3D11ShaderResourceView *view = nullptr;
        checkGraphics(device->CreateShaderResourceView(texture, nullptr, &view), "D3D11 YUV view");
        views[i].reset(view, releaseGraphics);
    }
}

struct d3d11PlaneRenderer::resources {
    ID3D11Device *device = nullptr;
    QSharedPointer<ID3D11DeviceContext> context;
    QSharedPointer<ID3D11VertexShader> vertex;
    QSharedPointer<ID3D11PixelShader> pixel[2];
    QSharedPointer<ID3D11SamplerState> sampler;
    QSharedPointer<ID3D11Buffer> constants;
    QSharedPointer<ID3D11RenderTargetView> output;
    ID3D11Texture2D *target = nullptr;
    QWeakPointer<AVFrame> uploaded;
    videoPlanes planes;
    QScopedPointer<cudaBridge> cuda;
};

d3d11PlaneRenderer::d3d11PlaneRenderer(void *device) : mData(new resources) {
    auto &r = *mData;
    auto *dev = static_cast<ID3D11Device *>(device);
    r.device = dev;
    ID3D11DeviceContext *context = nullptr;
    dev->GetImmediateContext(&context);
    r.context.reset(context, releaseGraphics);
    const auto vs = videoShader(true);
    ID3D11VertexShader *vertex = nullptr;
    checkGraphics(dev->CreateVertexShader(vs.constData(), vs.size(), nullptr, &vertex), "D3D11 vertex shader");
    r.vertex.reset(vertex, releaseGraphics);
    for (int i = 0; i < 2; ++i) {
        const auto ps = videoShader(false, i != 0);
        ID3D11PixelShader *pixel = nullptr;
        checkGraphics(dev->CreatePixelShader(ps.constData(), ps.size(), nullptr, &pixel), "D3D11 pixel shader");
        r.pixel[i].reset(pixel, releaseGraphics);
    }
    D3D11_SAMPLER_DESC samplerDesc{};
    samplerDesc.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    samplerDesc.AddressU = samplerDesc.AddressV = samplerDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    samplerDesc.ComparisonFunc = D3D11_COMPARISON_ALWAYS;
    samplerDesc.MaxLOD = D3D11_FLOAT32_MAX;
    ID3D11SamplerState *sampler = nullptr;
    checkGraphics(dev->CreateSamplerState(&samplerDesc, &sampler), "D3D11 sampler");
    r.sampler.reset(sampler, releaseGraphics);
    D3D11_BUFFER_DESC desc{};
    desc.ByteWidth = sizeof(videoLevels);
    desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    ID3D11Buffer *buffer = nullptr;
    checkGraphics(dev->CreateBuffer(&desc, nullptr, &buffer), "D3D11 constants");
    r.constants.reset(buffer, releaseGraphics);
}

d3d11PlaneRenderer::~d3d11PlaneRenderer() = default;

void d3d11PlaneRenderer::upload(const videoFrame &frame) {
    auto &r = *mData;
    if (r.uploaded.toStrongRef() == frame.surface) return;
    auto &p = r.planes;
    const auto &f = *frame.surface;
    const bool planar = f.format != AV_PIX_FMT_NV12 && f.format != AV_PIX_FMT_P010LE;
    if (p.size != QSize(f.width, f.height) || p.wide != frame.tenBit || p.planar != planar) {
        p = {};
        p.create(r.device, frame, true);
    }
    for (int i = 0; i < (p.planar ? 3 : 2); ++i) {
        const auto size = p.planeSize(i);
        const int bytes = size.width() * (i && !p.planar ? 2 : 1) * (p.wide ? 2 : 1);
        if (!f.data[i] || qAbs(f.linesize[i]) < bytes) throw QStringLiteral("软件帧平面跨度无效");
        D3D11_MAPPED_SUBRESOURCE mapped{};
        auto *texture = p.textures[i].data();
        checkGraphics(r.context->Map(texture, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped), "D3D11 upload");
        for (int y = 0; y < size.height(); ++y)
            memcpy(static_cast<uchar *>(mapped.pData) + y * mapped.RowPitch,
                   f.data[i] + qsizetype(y) * f.linesize[i], bytes);
        r.context->Unmap(texture, 0);
    }
    r.uploaded = frame.surface;
}

void d3d11PlaneRenderer::draw(const videoFrame &frame, const videoRenderTarget &target) {
    auto &r = *mData;
    const bool fromCuda = frame.surface->format == AV_PIX_FMT_CUDA;
    if (fromCuda) {
        if (!r.cuda) r.cuda.reset(new cudaBridge(r.device));
    } else {
        upload(frame);
    }
    const auto &p = fromCuda ? r.cuda->prepare(frame) : r.planes;
    auto *color = reinterpret_cast<ID3D11Texture2D *>(target.texture);
    if (color != r.target) {
        ID3D11RenderTargetView *rtv = nullptr;
        checkGraphics(r.device->CreateRenderTargetView(color, nullptr, &rtv), "D3D11 Qt target");
        r.output.reset(rtv, releaseGraphics);
        r.target = color;
    }
    D3D11_TEXTURE2D_DESC desc{};
    color->GetDesc(&desc);
    auto *ctx = r.context.data();
    const auto levels = yuvLevels(*frame.surface, frame.tenBit, p.size.width(), p.size.height());
    auto *buffer = r.constants.data();
    ctx->UpdateSubresource(buffer, 0, nullptr, &levels, 0, 0);
    ID3D11RenderTargetView *output = r.output.data();
    ctx->OMSetRenderTargets(1, &output, nullptr);
    ctx->OMSetBlendState(nullptr, nullptr, UINT_MAX);
    ctx->OMSetDepthStencilState(nullptr, 0);
    ctx->RSSetState(nullptr);
    D3D11_VIEWPORT viewport{0,0,float(desc.Width),float(desc.Height),0,1};
    ctx->RSSetViewports(1, &viewport);
    ctx->IASetInputLayout(nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(r.vertex.data(), nullptr, 0);
    ctx->GSSetShader(nullptr, nullptr, 0);
    ctx->PSSetShader(r.pixel[p.planar].data(), nullptr, 0);
    auto *sampler = r.sampler.data();
    ctx->PSSetSamplers(0, 1, &sampler);
    ctx->PSSetConstantBuffers(0, 1, &buffer);
    ID3D11ShaderResourceView *views[] = {p.views[0].data(), p.views[1].data(), p.views[2].data()};
    ctx->PSSetShaderResources(0, 3, views);
    ctx->Draw(3, 0);
    ID3D11ShaderResourceView *empty[3]{};
    ctx->PSSetShaderResources(0, 3, empty);
    ctx->OMSetRenderTargets(0, nullptr, nullptr);
}
