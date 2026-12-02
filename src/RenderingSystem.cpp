#include "../h/RenderingSystem.h"
#include "../h/ThrowIfFailed.h"
#include "../h/d3dUtil.h"
#include <algorithm>

namespace
{
    constexpr DXGI_FORMAT HistoryFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;

    D3D12_RESOURCE_BARRIER MakeTransition(
        ID3D12Resource* resource,
        D3D12_RESOURCE_STATES before,
        D3D12_RESOURCE_STATES after)
    {
        D3D12_RESOURCE_BARRIER barrier = {};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = resource;
        barrier.Transition.StateBefore = before;
        barrier.Transition.StateAfter = after;
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        return barrier;
    }
}

RenderingSystem::RenderingSystem(
    ID3D12Device* device,
    ID3D12CommandQueue* commandQueue,
    ID3D12GraphicsCommandList* commandList,
    ID3D12CommandAllocator* commandAllocator,
    ID3D12Fence* fence,
    UINT64& fenceValue,
    DXGI_FORMAT backBufferFormat)
    : mDevice(device)
    , mCommandQueue(commandQueue)
    , mCommandList(commandList)
    , mCommandAllocator(commandAllocator)
    , mFence(fence)
    , mFenceValue(fenceValue)
    , mBackBufferFormat(backBufferFormat)
{
}

RenderingSystem::~RenderingSystem()
{
    Shutdown();
}

bool RenderingSystem::Initialize(UINT width, UINT height)
{
    return Resize(width, height) && CreateLightingResources() && CreateShadowResources();
}

bool RenderingSystem::Resize(UINT width, UINT height)
{
    if (!CreateGBuffer(width, height))
        return false;

    CreateResolveTargets(width, height);
    mHistoryRead = 0;
    ResetHistory();
    return true;
}

bool RenderingSystem::CreateGBuffer(UINT width, UINT height)
{
    mGBuffer = std::make_unique<GBuffer>();
    return mGBuffer->Initialize(mDevice, width, height);
}

bool RenderingSystem::CreateLightingResources()
{
    auto vsLighting = d3dUtil::CompileShader(L"../src/lighting.hlsl", nullptr, "VS", "vs_5_0");
    auto psLighting = d3dUtil::CompileShader(L"../src/lighting.hlsl", nullptr, "PS", "ps_5_0");
    if (!vsLighting || !psLighting)
    {
        return false;
    }

    D3D12_DESCRIPTOR_RANGE gbufferRanges[4] = {};
    for (UINT i = 0; i < 4; ++i)
    {
        gbufferRanges[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        gbufferRanges[i].NumDescriptors = 1;
        gbufferRanges[i].BaseShaderRegister = i;
        gbufferRanges[i].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
    }

    gbufferRanges[3].OffsetInDescriptorsFromTableStart = GBuffer::SHADOW_SRV_INDEX;

    D3D12_ROOT_PARAMETER rootParams[4] = {};
    rootParams[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParams[0].DescriptorTable.NumDescriptorRanges = 4;
    rootParams[0].DescriptorTable.pDescriptorRanges = gbufferRanges;
    rootParams[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    rootParams[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParams[1].Descriptor.ShaderRegister = 0;
    rootParams[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    rootParams[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParams[2].Descriptor.ShaderRegister = 1;
    rootParams[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    rootParams[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParams[3].Descriptor.ShaderRegister = 2;
    rootParams[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_STATIC_SAMPLER_DESC samplers[2] = {};
    samplers[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    samplers[0].AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    samplers[0].AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    samplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    samplers[0].ShaderRegister = 0;
    samplers[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    samplers[0].MaxLOD = D3D12_FLOAT32_MAX;

    // Comparison-сэмплер для PCF через SampleCmp (как в референсе).
    samplers[1].Filter = D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
    samplers[1].AddressU = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
    samplers[1].AddressV = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
    samplers[1].AddressW = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
    samplers[1].ComparisonFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
    samplers[1].BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE;
    samplers[1].MinLOD = 0.0f;
    samplers[1].MaxLOD = D3D12_FLOAT32_MAX;
    samplers[1].ShaderRegister = 1;
    samplers[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_ROOT_SIGNATURE_DESC rootSigDesc = {};
    rootSigDesc.NumParameters = 4;
    rootSigDesc.pParameters = rootParams;
    rootSigDesc.NumStaticSamplers = 2;
    rootSigDesc.pStaticSamplers = samplers;
    rootSigDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

    ComPtr<ID3DBlob> serializedRootSig;
    ComPtr<ID3DBlob> errorBlob;
    ThrowIfFailed(D3D12SerializeRootSignature(
        &rootSigDesc,
        D3D_ROOT_SIGNATURE_VERSION_1,
        serializedRootSig.GetAddressOf(),
        errorBlob.GetAddressOf()));

    ThrowIfFailed(mDevice->CreateRootSignature(
        0,
        serializedRootSig->GetBufferPointer(),
        serializedRootSig->GetBufferSize(),
        IID_PPV_ARGS(&mLightingRootSignature)));

    D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc = {};
    psoDesc.VS = { vsLighting->GetBufferPointer(), vsLighting->GetBufferSize() };
    psoDesc.PS = { psLighting->GetBufferPointer(), psLighting->GetBufferSize() };
    psoDesc.pRootSignature = mLightingRootSignature.Get();
    psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    psoDesc.NumRenderTargets = 1;
    psoDesc.RTVFormats[0] = mBackBufferFormat;
    psoDesc.SampleDesc.Count = 1;
    psoDesc.SampleMask = UINT_MAX;
    psoDesc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    psoDesc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    psoDesc.RasterizerState.FrontCounterClockwise = FALSE;
    psoDesc.RasterizerState.DepthBias = D3D12_DEFAULT_DEPTH_BIAS;
    psoDesc.RasterizerState.DepthBiasClamp = D3D12_DEFAULT_DEPTH_BIAS_CLAMP;
    psoDesc.RasterizerState.SlopeScaledDepthBias = D3D12_DEFAULT_SLOPE_SCALED_DEPTH_BIAS;
    psoDesc.RasterizerState.DepthClipEnable = TRUE;
    psoDesc.RasterizerState.MultisampleEnable = FALSE;
    psoDesc.RasterizerState.AntialiasedLineEnable = FALSE;
    psoDesc.RasterizerState.ForcedSampleCount = 0;
    psoDesc.RasterizerState.ConservativeRaster = D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF;
    psoDesc.BlendState.AlphaToCoverageEnable = FALSE;
    psoDesc.BlendState.IndependentBlendEnable = FALSE;
    psoDesc.BlendState.RenderTarget[0].BlendEnable = TRUE;
    psoDesc.BlendState.RenderTarget[0].SrcBlend = D3D12_BLEND_ONE;
    psoDesc.BlendState.RenderTarget[0].DestBlend = D3D12_BLEND_ONE;
    psoDesc.BlendState.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
    psoDesc.BlendState.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
    psoDesc.BlendState.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_ONE;
    psoDesc.BlendState.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;
    psoDesc.BlendState.RenderTarget[0].LogicOpEnable = FALSE;
    psoDesc.BlendState.RenderTarget[0].LogicOp = D3D12_LOGIC_OP_NOOP;
    psoDesc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    psoDesc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    psoDesc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    psoDesc.DepthStencilState.DepthEnable = FALSE;
    psoDesc.DepthStencilState.StencilEnable = FALSE;

    ThrowIfFailed(mDevice->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&mLightingPSO)));

    CreateResolvePipeline(psoDesc);
    mLightingCB = std::make_unique<UploadBuffer<LightConstants>>(mDevice, 16, true);
    return true;
}

void RenderingSystem::CreateResolvePipeline(D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc)
{
    const auto ps = d3dUtil::CompileShader(L"../src/taa.hlsl", nullptr, "PS", "ps_5_0");
    D3D12_DESCRIPTOR_RANGE inputs = {};
    inputs.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    inputs.NumDescriptors = 3;

    D3D12_ROOT_PARAMETER params[2] = {};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[0].DescriptorTable = {1, &inputs};
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[1].Constants.Num32BitValues = 4;
    params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_STATIC_SAMPLER_DESC sampler = {};
    sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    sampler.MaxAnisotropy = 1;
    sampler.MaxLOD = D3D12_FLOAT32_MAX;
    sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_ROOT_SIGNATURE_DESC desc = {};
    desc.NumParameters = 2;
    desc.pParameters = params;
    desc.NumStaticSamplers = 1;
    desc.pStaticSamplers = &sampler;

    ComPtr<ID3DBlob> serialized;
    ThrowIfFailed(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1,
                                              serialized.GetAddressOf(), nullptr));
    ThrowIfFailed(mDevice->CreateRootSignature(0, serialized->GetBufferPointer(),
        serialized->GetBufferSize(), IID_PPV_ARGS(&mResolveRootSignature)));

    psoDesc.pRootSignature = mResolveRootSignature.Get();
    psoDesc.PS = { ps->GetBufferPointer(), ps->GetBufferSize() };
    psoDesc.BlendState.RenderTarget[0].BlendEnable = FALSE;
    psoDesc.NumRenderTargets = 2;
    psoDesc.RTVFormats[0] = HistoryFormat;
    psoDesc.RTVFormats[1] = mBackBufferFormat;
    ThrowIfFailed(mDevice->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&mResolvePSO)));
}

void RenderingSystem::CreateResolveTargets(UINT width, UINT height)
{
    D3D12_DESCRIPTOR_HEAP_DESC heapDesc = {};
    heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    heapDesc.NumDescriptors = 3;
    ThrowIfFailed(mDevice->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(mResolveRtvHeap.ReleaseAndGetAddressOf())));

    heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heapDesc.NumDescriptors = 6;
    heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    ThrowIfFailed(mDevice->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(mResolveSrvHeap.ReleaseAndGetAddressOf())));

    D3D12_RESOURCE_DESC desc = {};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = width;
    desc.Height = height;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = mBackBufferFormat;
    desc.SampleDesc.Count = 1;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

    D3D12_HEAP_PROPERTIES heap = {};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    auto rtv = mResolveRtvHeap->GetCPUDescriptorHandleForHeapStart();
    for (auto& texture : mResolveTextures)
    {
        ThrowIfFailed(mDevice->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(texture.ReleaseAndGetAddressOf())));
        mDevice->CreateRenderTargetView(texture.Get(), nullptr, rtv);
        desc.Format = HistoryFormat;
        rtv.ptr += mDevice->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    }

    auto srv = mResolveSrvHeap->GetCPUDescriptorHandleForHeapStart();
    const UINT stride = mGBuffer->GetSrvDescriptorSize();
    for (UINT read = 0; read < 2; ++read)
    {
        mDevice->CreateShaderResourceView(mResolveTextures[0].Get(), nullptr, srv);
        srv.ptr += stride;
        mDevice->CreateShaderResourceView(mResolveTextures[1 + read].Get(), nullptr, srv);
        srv.ptr += stride;
        mDevice->CreateShaderResourceView(mGBuffer->GetTexture(GBuffer::GBUFFER_MOTION), nullptr, srv);
        srv.ptr += stride;
    }
}

bool RenderingSystem::CreateShadowResources()
{
    // Root signature теневого прохода: один CBV b0 (ObjectConstants).
    D3D12_ROOT_PARAMETER rootParam = {};
    rootParam.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParam.Descriptor.ShaderRegister = 0;
    rootParam.ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;

    D3D12_ROOT_SIGNATURE_DESC rootSigDesc = {};
    rootSigDesc.NumParameters = 1;
    rootSigDesc.pParameters = &rootParam;
    rootSigDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

    ComPtr<ID3DBlob> serializedRootSig;
    ComPtr<ID3DBlob> errorBlob;
    ThrowIfFailed(D3D12SerializeRootSignature(
        &rootSigDesc,
        D3D_ROOT_SIGNATURE_VERSION_1,
        serializedRootSig.GetAddressOf(),
        errorBlob.GetAddressOf()));

    ThrowIfFailed(mDevice->CreateRootSignature(
        0,
        serializedRootSig->GetBufferPointer(),
        serializedRootSig->GetBufferSize(),
        IID_PPV_ARGS(&mShadowRootSignature)));

    auto vsShadow = d3dUtil::CompileShader(L"../src/shaders.hlsl", nullptr, "VS_Shadow", "vs_5_0");
    if (!vsShadow)
    {
        return false;
    }

    D3D12_INPUT_ELEMENT_DESC shadowInputLayout[] =
    {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 }
    };

    D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc = {};
    psoDesc.VS = { vsShadow->GetBufferPointer(), vsShadow->GetBufferSize() };
    psoDesc.pRootSignature = mShadowRootSignature.Get();
    psoDesc.InputLayout = { shadowInputLayout, sizeof(shadowInputLayout) / sizeof(shadowInputLayout[0]) };
    psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    psoDesc.NumRenderTargets = 0;
    psoDesc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    psoDesc.SampleDesc.Count = 1;
    psoDesc.SampleMask = UINT_MAX;
    psoDesc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    psoDesc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    psoDesc.RasterizerState.FrontCounterClockwise = FALSE;
    // Смещение глубины против acne-полос: константное + по наклону полигона.
    psoDesc.RasterizerState.DepthBias = 1000;
    psoDesc.RasterizerState.DepthBiasClamp = 0.0f;
    psoDesc.RasterizerState.SlopeScaledDepthBias = 1.0f;
    psoDesc.RasterizerState.DepthClipEnable = TRUE;
    psoDesc.BlendState.AlphaToCoverageEnable = FALSE;
    psoDesc.BlendState.IndependentBlendEnable = FALSE;
    psoDesc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    psoDesc.DepthStencilState.DepthEnable = TRUE;
    psoDesc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    psoDesc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
    psoDesc.DepthStencilState.StencilEnable = FALSE;

    ThrowIfFailed(mDevice->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&mShadowPSO)));
    return true;
}

void RenderingSystem::GeometryPass(
    ID3D12PipelineState* geometryPSO,
    ID3D12RootSignature* geometryRootSignature,
    ID3D12DescriptorHeap* sceneHeap,
    UINT descriptorSize,
    UINT materialSrvOffset,
    const std::vector<Submesh>& submeshes,
    const std::vector<uint32_t>& drawList,
    const std::vector<Material>& materials,
    const D3D12_VERTEX_BUFFER_VIEW& vertexBufferView,
    const D3D12_INDEX_BUFFER_VIEW& indexBufferView,
    ID3D12Resource* depthStencilBuffer,
    D3D12_CPU_DESCRIPTOR_HANDLE dsvHandle,
    const D3D12_VIEWPORT& viewport,
    const D3D12_RECT& scissorRect)
{
    if (!mGBuffer)
    {
        return;
    }

    ThrowIfFailed(mCommandAllocator->Reset());
    ThrowIfFailed(mCommandList->Reset(mCommandAllocator, geometryPSO));

    D3D12_RESOURCE_BARRIER gbufferToRT[GBuffer::GBUFFER_COUNT] = {
        MakeTransition(mGBuffer->GetTexture(GBuffer::GBUFFER_ALBEDO), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET),
        MakeTransition(mGBuffer->GetTexture(GBuffer::GBUFFER_NORMAL), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET),
        MakeTransition(mGBuffer->GetTexture(GBuffer::GBUFFER_DEPTH), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET),
        MakeTransition(mGBuffer->GetTexture(GBuffer::GBUFFER_MOTION), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET)
    };
    mCommandList->ResourceBarrier(GBuffer::GBUFFER_COUNT, gbufferToRT);

    D3D12_RESOURCE_BARRIER depthBarrier = MakeTransition(
        depthStencilBuffer,
        D3D12_RESOURCE_STATE_DEPTH_READ,
        D3D12_RESOURCE_STATE_DEPTH_WRITE);
    mCommandList->ResourceBarrier(1, &depthBarrier);

    mGBuffer->ClearRenderTargets(mCommandList);
    mCommandList->ClearDepthStencilView(dsvHandle, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);

    D3D12_CPU_DESCRIPTOR_HANDLE rtvs[GBuffer::GBUFFER_COUNT] = {
        mGBuffer->GetRTV(GBuffer::GBUFFER_ALBEDO),
        mGBuffer->GetRTV(GBuffer::GBUFFER_NORMAL),
        mGBuffer->GetRTV(GBuffer::GBUFFER_DEPTH),
        mGBuffer->GetRTV(GBuffer::GBUFFER_MOTION)
    };
    mCommandList->OMSetRenderTargets(GBuffer::GBUFFER_COUNT, rtvs, FALSE, &dsvHandle);
    mCommandList->RSSetViewports(1, &viewport);
    mCommandList->RSSetScissorRects(1, &scissorRect);
    mCommandList->SetGraphicsRootSignature(geometryRootSignature);

    ID3D12DescriptorHeap* heaps[] = { sceneHeap };
    mCommandList->SetDescriptorHeaps(1, heaps);
    mCommandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    mCommandList->IASetVertexBuffers(0, 1, &vertexBufferView);
    mCommandList->IASetIndexBuffer(&indexBufferView);

    for (uint32_t submeshIndex : drawList)
    {
        if (submeshIndex >= submeshes.size())
        {
            continue;
        }

        const auto& sm = submeshes[submeshIndex];
        const Material* mat = nullptr;

        for (const auto& material : materials)
        {
            if (material.Name == sm.MaterialName)
            {
                mat = &material;
                break;
            }
        }

        if (!mat)
        {
            continue;
        }

        D3D12_GPU_DESCRIPTOR_HANDLE cbvHandle = sceneHeap->GetGPUDescriptorHandleForHeapStart();
        cbvHandle.ptr += submeshIndex * descriptorSize;
        mCommandList->SetGraphicsRootDescriptorTable(0, cbvHandle);

        D3D12_GPU_DESCRIPTOR_HANDLE srvHandle = sceneHeap->GetGPUDescriptorHandleForHeapStart();
        srvHandle.ptr += (materialSrvOffset + mat->SrvHeapIndex) * descriptorSize;
        mCommandList->SetGraphicsRootDescriptorTable(1, srvHandle);

        mCommandList->DrawIndexedInstanced(sm.IndexCount, 1, sm.IndexStart, 0, 0);
    }

    D3D12_RESOURCE_BARRIER gbufferToSRV[GBuffer::GBUFFER_COUNT] = {
        MakeTransition(mGBuffer->GetTexture(GBuffer::GBUFFER_ALBEDO), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
        MakeTransition(mGBuffer->GetTexture(GBuffer::GBUFFER_NORMAL), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
        MakeTransition(mGBuffer->GetTexture(GBuffer::GBUFFER_DEPTH), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
        MakeTransition(mGBuffer->GetTexture(GBuffer::GBUFFER_MOTION), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE)
    };
    mCommandList->ResourceBarrier(GBuffer::GBUFFER_COUNT, gbufferToSRV);

    depthBarrier = MakeTransition(
        depthStencilBuffer,
        D3D12_RESOURCE_STATE_DEPTH_WRITE,
        D3D12_RESOURCE_STATE_DEPTH_READ);
    mCommandList->ResourceBarrier(1, &depthBarrier);

    ThrowIfFailed(mCommandList->Close());
    ID3D12CommandList* cmdLists[] = { mCommandList };
    mCommandQueue->ExecuteCommandLists(1, cmdLists);
    FlushCommandQueue();
}

void RenderingSystem::LightingPass(
    ID3D12Resource* backBuffer,
    D3D12_CPU_DESCRIPTOR_HANDLE backBufferRtv,
    const std::vector<Light>& lights,
    const DirectX::XMFLOAT3& cameraPos,
    const D3D12_VIEWPORT& viewport,
    const D3D12_RECT& scissorRect,
    IDXGISwapChain* swapChain,
    UploadBuffer<CameraConstants>* cameraCB,
    UploadBuffer<ShadowConstants>* shadowCB)
{
    ThrowIfFailed(mCommandAllocator->Reset());
    ThrowIfFailed(mCommandList->Reset(mCommandAllocator, mLightingPSO.Get()));

    const auto transition = [this](ID3D12Resource* resource, D3D12_RESOURCE_STATES before,
                                   D3D12_RESOURCE_STATES after)
    {
        const auto barrier = MakeTransition(resource, before, after);
        mCommandList->ResourceBarrier(1, &barrier);
    };
    ID3D12Resource* current = mResolveTextures[0].Get();
    transition(current, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    const auto currentRtv = mResolveRtvHeap->GetCPUDescriptorHandleForHeapStart();

    mCommandList->RSSetViewports(1, &viewport);
    mCommandList->RSSetScissorRects(1, &scissorRect);

    const float clearColor[] = { 0.0f, 0.0f, 0.0f, 1.0f };
    mCommandList->ClearRenderTargetView(currentRtv, clearColor, 0, nullptr);
    mCommandList->OMSetRenderTargets(1, &currentRtv, TRUE, nullptr);

    mCommandList->SetGraphicsRootSignature(mLightingRootSignature.Get());
    ID3D12DescriptorHeap* heaps[] = { mGBuffer->GetSrvHeap() };
    mCommandList->SetDescriptorHeaps(1, heaps);
    mCommandList->SetGraphicsRootDescriptorTable(0, mGBuffer->GetSrvHeap()->GetGPUDescriptorHandleForHeapStart());
    mCommandList->SetGraphicsRootConstantBufferView(2, cameraCB->Resource()->GetGPUVirtualAddress());
    if (shadowCB)
    {
        mCommandList->SetGraphicsRootConstantBufferView(3, shadowCB->Resource()->GetGPUVirtualAddress());
    }

    mCommandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    const D3D12_GPU_VIRTUAL_ADDRESS baseAddr = mLightingCB->Resource()->GetGPUVirtualAddress();
    const UINT elementSize = mLightingCB->GetElementSize();

    for (UINT i = 0; i < lights.size(); ++i)
    {
        LightConstants lightConstants;
        lightConstants.SetFromLight(lights[i], cameraPos);
        mLightingCB->CopyData(i, lightConstants);

        const D3D12_GPU_VIRTUAL_ADDRESS cbAddr = baseAddr + i * elementSize;
        mCommandList->SetGraphicsRootConstantBufferView(1, cbAddr);
        mCommandList->DrawInstanced(3, 1, 0, 0);
    }

    transition(current, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    const UINT writeIndex = 1 - mHistoryRead;
    ID3D12Resource* output = mResolveTextures[1 + writeIndex].Get();
    transition(output, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);

    auto outputRtv = currentRtv;
    outputRtv.ptr += (1 + writeIndex) * mDevice->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    transition(backBuffer, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
    const D3D12_CPU_DESCRIPTOR_HANDLE resolveRtvs[] = {outputRtv, backBufferRtv};
    mCommandList->OMSetRenderTargets(2, resolveRtvs, FALSE, nullptr);
    mCommandList->SetPipelineState(mResolvePSO.Get());
    mCommandList->SetGraphicsRootSignature(mResolveRootSignature.Get());
    ID3D12DescriptorHeap* resolveHeaps[] = { mResolveSrvHeap.Get() };
    mCommandList->SetDescriptorHeaps(1, resolveHeaps);
    auto inputs = mResolveSrvHeap->GetGPUDescriptorHandleForHeapStart();
    inputs.ptr += 3 * mHistoryRead * mGBuffer->GetSrvDescriptorSize();
    mCommandList->SetGraphicsRootDescriptorTable(0, inputs);
    const UINT settings[] = {
        TaaEnabled && mHistoryValid && !ShowMotion, ReprojectionEnabled, ClampEnabled, ShowMotion
    };
    mCommandList->SetGraphicsRoot32BitConstants(1, 4, settings, 0);
    mCommandList->DrawInstanced(3, 1, 0, 0);

    transition(output, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    transition(backBuffer, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);

    ThrowIfFailed(mCommandList->Close());
    ID3D12CommandList* cmdLists[] = { mCommandList };
    mCommandQueue->ExecuteCommandLists(1, cmdLists);

    ThrowIfFailed(swapChain->Present(0, 0));
    mHistoryRead = writeIndex;
    mHistoryValid = TaaEnabled && !ShowMotion;
}

void RenderingSystem::Shutdown()
{
    FlushCommandQueue();

    if (mGBuffer)
    {
        mGBuffer->Shutdown();
        mGBuffer.reset();
    }

    for (auto& texture : mResolveTextures)
        texture.Reset();
    mResolveRtvHeap.Reset();
    mResolveSrvHeap.Reset();
    mResolveRootSignature.Reset();
    mResolvePSO.Reset();
    mLightingCB.reset();
    mLightingPSO.Reset();
    mLightingRootSignature.Reset();
    mShadowPSO.Reset();
    mShadowRootSignature.Reset();
}

void RenderingSystem::FlushCommandQueue()
{
    ++mFenceValue;
    mCommandQueue->Signal(mFence, mFenceValue);

    if (mFence->GetCompletedValue() < mFenceValue)
    {
        HANDLE eventHandle = CreateEventEx(nullptr, nullptr, 0, EVENT_ALL_ACCESS);
        mFence->SetEventOnCompletion(mFenceValue, eventHandle);
        WaitForSingleObject(eventHandle, INFINITE);
        CloseHandle(eventHandle);
    }
}
