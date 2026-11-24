import QtQuick
import QtQuick3D

CustomMaterial {
    property Texture baseColor: Texture {
        source: "../shared/maps/texture_withAlpha.png"
        generateMipmaps: true
        mipFilter: Texture.Linear
    }
    sourceBlend: CustomMaterial.SrcAlpha
    destinationBlend: CustomMaterial.OneMinusSrcAlpha
    cullMode: CustomMaterial.BackFaceCulling

    fragmentShader: "depthdraw.frag"
}
