#pragma once

#include <DirectXMath.h>
#include <DirectXCollision.h>
#include <array>
#include <cstdint>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <memory>
#include <string>
#include <vector>
#include <windows.h>
#include <wrl/client.h>
#include "../h/CameraConstants.h"
#include "../h/ObjectConstants.h"
#include "../h/Timer.h"
#include "../h/UploadBuffer.h"
#include "../h/vertex.h"
#include "Light.h"
#include "Material.h"
#include "MathHelper.h"
#include "RenderingSystem.h"
#include "Submesh.h"
#include "Terrain.h"
#include "ThrowIfFailed.h"
#include "Window.h"

using Microsoft::WRL::ComPtr;
using namespace DirectX;

class DirectXApp
{
public:
    DirectXApp(Window& window);
    ~DirectXApp();

    bool Initialize();
    void Shutdown();
    int Run();
    virtual bool InitializeApp();
    virtual void Update(const Timer& gt);
    virtual void Draw(const Timer& gt);
    void BuildObj(const std::string& path);
    virtual void CalculateFrameStats();
    void StopTimer() { mTimer.Stop(); }
    void StartTimer() { mTimer.Start(); }
    bool IsPaused() const { return mAppPaused; }
    Timer& GetTimer() { return mTimer; }
    virtual void OnMouseDown(WPARAM btnState, int x, int y);
    virtual void OnMouseUp(WPARAM btnState, int x, int y);
    virtual void OnMouseMove(WPARAM btnState, int x, int y);
    virtual void OnResize();
    virtual void OnKeyDown(WPARAM wParam);
    void SetDirectXApp(DirectXApp* app) { dxApp = app; }
    DirectXApp* GetDirectXApp() const { return dxApp; }

private:
    std::vector<Light> mLights;
    std::unique_ptr<RenderingSystem> mRenderingSystem;
    std::unique_ptr<UploadBuffer<CameraConstants>> mCameraCB;

    float mYaw = 0.0f;
    float mPitch = 0.0f;
    float mUVOffsetU = 0.0f;
    float mUVOffsetV = 0.0f;
    float mUVScaleU = 1.0f;
    float mUVScaleV = 1.0f;
    bool mAnimateTextures = false;

    std::vector<Submesh> mSubmeshes;
    std::vector<Material> mMaterials;
    void CreateTextureFromTGA(const std::string& path, Microsoft::WRL::ComPtr<ID3D12Resource>& texture);
    void CreateTextureFromPixels(UINT width, UINT height, const uint8_t* pixels, UINT sourceRowPitch,
                                 DXGI_FORMAT format, Microsoft::WRL::ComPtr<ID3D12Resource>& texture);
    void CreateColorTexture(const DirectX::XMFLOAT3& color, Microsoft::WRL::ComPtr<ID3D12Resource>& texture);
    bool IsCurtainMaterialName(const std::string& materialName) const;
    UINT GetMaterialSrvOffset() const;

    // Ландшафт: квадродерево, LOD и отсечение по пирамиде видимости.
    Terrain mTerrain;
    std::vector<uint32_t> mSponzaDrawList;
    std::vector<uint32_t> mTerrainDrawList;
    std::vector<uint32_t> mTerrainShadowSubmeshes;
    std::vector<uint32_t> mShadowDrawList;
    std::vector<uint8_t> mSubmeshLevels;
    UINT mSponzaSubmeshCount = 0;
    UINT mTerrainSubmeshOffset = 0;
    int mCurrentScene = 0;
    int mTerrainViewMode = 0;
    bool mFrustumCullingEnabled = true;
    bool mTerrainLodEnabled = true;
    UINT mLastDrawnTerrainTiles = 0;
    UINT mLastTerrainTriangles = 0;
    UINT mLastCulledTerrainNodes = 0;
    std::array<UINT, 5> mTerrainLevelCounts = {};
    void SetScene(int scene);
    void ResetTemporalState();
    void BuildTaaDemo(std::vector<Vertex>& vertices, std::vector<uint32_t>& indices);

    std::vector<uint32_t> mTaaDemoDrawList;
    void BuildAtmosphereDemo(std::vector<Vertex>& vertices, std::vector<uint32_t>& indices);
    std::vector<uint32_t> mAtmosphereDrawList;
    XMFLOAT4X4 mPreviousViewProj = MathHelper::Identity4x4();
    UINT mJitterFrame = 0;
    bool mPreviousFrameValid = false;
    bool mAnimateDemo = false;
    float mDemoTime = 0.0f;
    float mPreviousDemoX = 0.0f;
    float mPreviousTime = 0.0f;
    void UpdateTerrainDrawLists(const DirectX::BoundingFrustum& frustum);
    void BuildTerrainRootSignature();
    void BuildTerrainPSOs();

    // Каскадные тени (CSM): pecypcы, нелинейные сплиты, рендер глубины.
    void CreateShadowResources();
    void UpdateCascades();
    void RenderShadowMaps();
    float mRayleighScale = 1.0f;
    float mMieCoefficient = 2e-6f;
    float mSunAzimuth = DirectX::XM_PIDIV2;
    float mSunElevation = DirectX::XM_PI / 9.0f;
    bool mAtmosphereOnObjects = true;

    bool GetDirectionalLightDir(DirectX::XMFLOAT3& outDir) const;

    DirectXApp* dxApp = nullptr;
    XMFLOAT3 mEyePos = XMFLOAT3(0.0f, 0.0f, 0.0f);
    Window& window;

    ComPtr<IDXGIFactory4> dxgiFactory;
    ComPtr<IDXGIAdapter1> adapter;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> mCommandQueue;
    ComPtr<ID3D12CommandAllocator> mDirectCmdListAlloc;
    ComPtr<ID3D12GraphicsCommandList> mCommandList;
    ComPtr<ID3D12Fence> mFence;
    UINT64 mFenceValue = 0;

    ComPtr<IDXGISwapChain3> mSwapChain;
    static const int SwapChainBufferCount = 2;
    ComPtr<ID3D12Resource> mSwapChainBuffer[SwapChainBufferCount];

    ComPtr<ID3D12DescriptorHeap> mRtvHeap;
    ComPtr<ID3D12DescriptorHeap> mDsvHeap;
    ComPtr<ID3D12DescriptorHeap> mCbvHeap;
    ComPtr<ID3D12Resource> mDepthStencilBuffer;

    UINT mRtvDescriptorSize = 0;
    UINT mDsvDescriptorSize = 0;
    UINT mCbvSrvUavDescriptorSize = 0;

    DXGI_FORMAT mBackBufferFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
    DXGI_FORMAT mDepthStencilFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;

    int mClientWidth = 800;
    int mClientHeight = 600;
    D3D12_VIEWPORT mScreenViewport;
    D3D12_RECT mScissorRect;

    Timer mTimer;
    bool mAppPaused = false;
    bool mResizing = false;
    int mFrameCount = 0;
    float mTimeElapsed = 0.0f;
    std::wstring mMainWndCaption = L"DirectX 12 Framework";

    std::vector<D3D12_INPUT_ELEMENT_DESC> mInputLayout;
    ComPtr<ID3D12Resource> mVertexBufferGPU;
    ComPtr<ID3D12Resource> mVertexBufferUploader;
    D3D12_VERTEX_BUFFER_VIEW mVertexBufferView;
    ComPtr<ID3D12Resource> mIndexBufferGPU;
    ComPtr<ID3D12Resource> mIndexBufferUploader;
    D3D12_INDEX_BUFFER_VIEW mIndexBufferView;

    ComPtr<ID3DBlob> mvsByteCode = nullptr;
    ComPtr<ID3DBlob> mpsByteCode = nullptr;
    std::unique_ptr<UploadBuffer<ObjectConstants>> mObjectCB = nullptr;
    ComPtr<ID3D12RootSignature> mRootSignature;
    ComPtr<ID3D12PipelineState> mPSO;
    ComPtr<ID3D12PipelineState> mWireframePSO;
    ComPtr<ID3DBlob> mTerrainVSByteCode = nullptr;
    ComPtr<ID3DBlob> mTerrainPSByteCode = nullptr;
    ComPtr<ID3D12RootSignature> mTerrainRootSignature;
    ComPtr<ID3D12PipelineState> mTerrainPSO;
    ComPtr<ID3D12PipelineState> mTerrainWireframePSO;
    ComPtr<ID3D12Resource> mTerrainNormalTexture;
    bool mWireframeMode = false;

    // Ресурсы каскадных теней.
    ComPtr<ID3D12Resource> mShadowMap;
    ComPtr<ID3D12DescriptorHeap> mShadowDsvHeap;
    std::unique_ptr<UploadBuffer<ShadowConstants>> mShadowCB;
    XMFLOAT4X4 mCascadeViewProj[kNumCascades] = {};
    D3D12_VIEWPORT mShadowViewport = {};
    D3D12_RECT mShadowScissor = {};
    bool mShadowMapStateIsSrv = false;

    POINT mLastMousePos;
    XMFLOAT4X4 mWorld = MathHelper::Identity4x4();
    XMFLOAT4X4 mView = MathHelper::Identity4x4();
    XMFLOAT4X4 mProj = MathHelper::Identity4x4();
    UINT mIndexCount = 0;

    bool CreateDXGIFactory();
    bool GetHardwareAdapter();
    bool CreateD3DDevice();
    bool CreateCommandObjects();
    bool CreateFence();
    void FlushCommandQueue();
    bool CreateSwapChain();
    void QueryDescriptorSizes();
    bool CreateDescriptorHeaps();
    bool CreateRenderTargetViews();
    bool CreateDepthStencilBuffer();
    void CreateViewportAndScissor();
    void SetViewportAndScissor();
    void BuildInputLayout();
    void BuildShaders();
    void BuildConstantBuffer();
    void BuildRootSignature();
    void BuildPSO();
    void BuildWireframePSO();
    ID3D12Resource* CurrentBackBuffer() const;
    D3D12_CPU_DESCRIPTOR_HANDLE CurrentBackBufferView() const;
    D3D12_CPU_DESCRIPTOR_HANDLE DepthStencilView() const { return mDsvHeap->GetCPUDescriptorHandleForHeapStart(); }
};
