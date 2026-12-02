#pragma once

#include <d3d12.h>
#include <dxgi1_6.h>
#include <cstdint>
#include <memory>
#include <vector>
#include <wrl/client.h>
#include "CameraConstants.h"
#include "GBuffer.h"
#include "Light.h"
#include "Material.h"
#include "Submesh.h"
#include "UploadBuffer.h"

using Microsoft::WRL::ComPtr;

class RenderingSystem
{
public:
    RenderingSystem(
        ID3D12Device* device,
        ID3D12CommandQueue* commandQueue,
        ID3D12GraphicsCommandList* commandList,
        ID3D12CommandAllocator* commandAllocator,
        ID3D12Fence* fence,
        UINT64& fenceValue,
        DXGI_FORMAT backBufferFormat);

    ~RenderingSystem();

    bool Initialize(UINT width, UINT height);
    void Shutdown();
    bool Resize(UINT width, UINT height);
    void ResetHistory() { mHistoryValid = false; }

    bool TaaEnabled = true;
    bool ReprojectionEnabled = true;
    bool ClampEnabled = true;
    bool ShowMotion = false;
    void FlushCommandQueue();

    void GeometryPass(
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
        const D3D12_RECT& scissorRect);

    void LightingPass(
        ID3D12Resource* backBuffer,
        D3D12_CPU_DESCRIPTOR_HANDLE backBufferRtv,
        const std::vector<Light>& lights,
        const DirectX::XMFLOAT3& cameraPos,
        const D3D12_VIEWPORT& viewport,
        const D3D12_RECT& scissorRect,
        IDXGISwapChain* swapChain,
        UploadBuffer<CameraConstants>* cameraCB,
        UploadBuffer<ShadowConstants>* shadowCB);

    GBuffer* GetGBuffer() const { return mGBuffer.get(); }
    ID3D12PipelineState* GetShadowPSO() const { return mShadowPSO.Get(); }
    ID3D12RootSignature* GetShadowRootSignature() const { return mShadowRootSignature.Get(); }

private:
    bool CreateGBuffer(UINT width, UINT height);
    bool CreateLightingResources();
    bool CreateShadowResources();
    void CreateResolvePipeline(D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc);
    void CreateResolveTargets(UINT width, UINT height);

    ID3D12Device* mDevice;
    ID3D12CommandQueue* mCommandQueue;
    ID3D12GraphicsCommandList* mCommandList;
    ID3D12CommandAllocator* mCommandAllocator;
    ID3D12Fence* mFence;
    UINT64& mFenceValue;
    DXGI_FORMAT mBackBufferFormat;
    ComPtr<ID3D12Resource> mResolveTextures[3]; // Lit color, then two history textures.
    ComPtr<ID3D12DescriptorHeap> mResolveRtvHeap;
    ComPtr<ID3D12DescriptorHeap> mResolveSrvHeap;
    ComPtr<ID3D12RootSignature> mResolveRootSignature;
    ComPtr<ID3D12PipelineState> mResolvePSO;
    UINT mHistoryRead = 0;
    bool mHistoryValid = false;

    std::unique_ptr<GBuffer> mGBuffer;
    std::unique_ptr<UploadBuffer<LightConstants>> mLightingCB;
    ComPtr<ID3D12PipelineState> mLightingPSO;
    ComPtr<ID3D12RootSignature> mLightingRootSignature;
    ComPtr<ID3D12PipelineState> mShadowPSO;
    ComPtr<ID3D12RootSignature> mShadowRootSignature;
};
