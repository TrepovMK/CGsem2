#pragma once

#include <DirectXMath.h>

struct CameraConstants
{
    DirectX::XMFLOAT4X4 mInvViewProj;
    DirectX::XMFLOAT3 mCameraPos;
    float mPadding1;
    DirectX::XMFLOAT2 mScreenSize;
    DirectX::XMFLOAT2 mPadding;

    DirectX::XMFLOAT3 mSunDirection = {0.0f, 1.0f, 0.0f};
    float mRayleighScale = 1.0f;
    float mMieCoefficient = 2e-6f;
    unsigned int mAtmosphereOnObjects = 1;
    DirectX::XMFLOAT2 mAtmospherePadding = {};

    CameraConstants()
        : mCameraPos(0.0f, 0.0f, 0.0f)
        , mPadding1(0.0f)
        , mScreenSize(800.0f, 600.0f)
        , mPadding(0.0f, 0.0f)
    {
        DirectX::XMStoreFloat4x4(&mInvViewProj, DirectX::XMMatrixIdentity());
    }
};
