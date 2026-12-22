# Copyright © 2023 CCP ehf.

cmake_minimum_required(VERSION 3.16)

if(WITH_GRANNY)
    message("Compiling with Granny for .gr2 file support")
endif()

project(trinity VERSION 1.0.0)

if(BUILD_FOR_PYTHON_2)
    find_package(libSquish REQUIRED)
    add_library(unofficial::libsquish::squish ALIAS SQUISH::SQUISH)
    find_package(FidelityFX_CAS REQUIRED)
    add_library(AMD::FidelityFX::CAS ALIAS AMD::FidelityFX_CAS)
    find_package(CACAO REQUIRED)
    add_library(AMD::FidelityFX::CACAO ALIAS AMD::CACAO)
    find_package(IntelTBB REQUIRED)
    add_library(TBB::tbb ALIAS Intel::TBB)
    find_package(VMA REQUIRED)
    add_library(GPUOpen::VulkanMemoryAllocator ALIAS GPUOpen::VMA)
    find_package(CarbonTrinityAudioAPI REQUIRED)
    add_library(CcpTrinityAudioAPI ALIAS CarbonTrinityAudioAPI)
    find_package(Destiny)
else()
    find_package(unofficial-libsquish CONFIG REQUIRED)
    find_package(amd-fidelityfx-cas CONFIG REQUIRED)
    find_package(amd-fidelityfx-cacao CONFIG REQUIRED)
    find_package(TBB CONFIG REQUIRED)
    find_package(VulkanHeaders CONFIG) # Required for VulkanMemoryAllocator
    find_package(VulkanMemoryAllocator CONFIG REQUIRED)
    find_package(carbon-trinityaudioapi CONFIG REQUIRED)
    find_package(carbon-destiny CONFIG REQUIRED)
endif()

set(PUBLIC_HEADER_FILES
    include/ITr2AnimationUpdater.h
    include/ITr2BoundingBox.h
    include/ITr2DebugRenderer.h
    include/ITr2GpuBuffer.h
    include/ITr2InstanceData.h
    include/ITr2Interior.h
    include/ITr2MultiPassScene.h
    include/ITr2Scene.h
    include/ITr2Updateable.h
    include/ITr2ValueBinding.h
    include/ITriColor.h
    include/ITriDevice.h
    include/ITriDuration.h
    include/ITriEffectParameter.h
    include/ITriMatrix.h
    include/ITriQuaternion.h
    include/ITriTargetable.h
    include/ITriTextureRes.h
    include/ITriVector.h
    include/Point.h
    include/Rect.h
    include/Tr2Curve.h
    include/Tr2WindowHandle.h
    include/TriColor.h
    include/TriCurveSetTime.h
    include/TriMath.h
    include/TriMath.h
    include/TriQuaternion.h
    include/TriVector.h
)

if(BUILD_FOR_PYTHON_2)
    # This is only needed for py2 as the file now belongs in blue.
    # Unfortunatly the blue py2 branch cannot be updated at present due to security vulnerability work.
    # The file version in the older blue versions had diverged from this one is incompatible.
    list(APPEND PUBLIC_HEADER_FILES include/ITr2DebugRenderer2.h)
endif()

set(_SOURCES
    Audio/Tr2AudioStretchAuto.cpp
    Audio/Tr2AudioStretchAuto.h
    Audio/Tr2AudioStretchAuto_Blue.cpp
    Audio/Tr2AudioStretchBase.cpp
    Audio/Tr2AudioStretchBase.h
    Audio/Tr2AudioStretchBase_Blue.cpp
    Controllers/Actions/ITr2ControllerAction.h
    Controllers/Actions/Tr2ActionAnimateCurveSet.cpp
    Controllers/Actions/Tr2ActionAnimateCurveSet.h
    Controllers/Actions/Tr2ActionAnimateCurveSet_Blue.cpp
    Controllers/Actions/Tr2ActionAnimateValue.cpp
    Controllers/Actions/Tr2ActionAnimateValue.h
    Controllers/Actions/Tr2ActionAnimateValue_Blue.cpp
    Controllers/Actions/Tr2ActionBindRTPC.cpp
    Controllers/Actions/Tr2ActionBindRTPC.h
    Controllers/Actions/Tr2ActionBindRTPC_Blue.cpp
    Controllers/Actions/Tr2ActionCallback.cpp
    Controllers/Actions/Tr2ActionCallback.h
    Controllers/Actions/Tr2ActionCallback_Blue.cpp
    Controllers/Actions/Tr2ActionChildEffect.cpp
    Controllers/Actions/Tr2ActionChildEffect.h
    Controllers/Actions/Tr2ActionChildEffect_Blue.cpp
    Controllers/Actions/Tr2ActionOverlay.cpp
    Controllers/Actions/Tr2ActionOverlay.h
    Controllers/Actions/Tr2ActionOverlay_Blue.cpp
    Controllers/Actions/Tr2ActionPlayCurveSet.cpp
    Controllers/Actions/Tr2ActionPlayCurveSet.h
    Controllers/Actions/Tr2ActionPlayCurveSet_Blue.cpp
    Controllers/Actions/Tr2ActionPlayMeshAnimation.cpp
    Controllers/Actions/Tr2ActionPlayMeshAnimation.h
    Controllers/Actions/Tr2ActionPlayMeshAnimation_Blue.cpp
    Controllers/Actions/Tr2ActionPlaySound.cpp
    Controllers/Actions/Tr2ActionPlaySound.h
    Controllers/Actions/Tr2ActionPlaySound_Blue.cpp
    Controllers/Actions/Tr2ActionPython.cpp
    Controllers/Actions/Tr2ActionPython.h
    Controllers/Actions/Tr2ActionPython_Blue.cpp
    Controllers/Actions/Tr2ActionResetClipSphereCenter.cpp
    Controllers/Actions/Tr2ActionResetClipSphereCenter.h
    Controllers/Actions/Tr2ActionResetClipSphereCenter_Blue.cpp
    Controllers/Actions/Tr2ActionSetAttenuationScaling.cpp
    Controllers/Actions/Tr2ActionSetAttenuationScaling.h
    Controllers/Actions/Tr2ActionSetAttenuationScaling_Blue.cpp
    Controllers/Actions/Tr2ActionSetAudioEmitterPrefix.cpp
    Controllers/Actions/Tr2ActionSetAudioEmitterPrefix.h
    Controllers/Actions/Tr2ActionSetAudioEmitterPrefix_Blue.cpp
    Controllers/Actions/Tr2ActionSetAudioSwitch.cpp
    Controllers/Actions/Tr2ActionSetAudioSwitch.h
    Controllers/Actions/Tr2ActionSetAudioSwitch_Blue.cpp
    Controllers/Actions/Tr2ActionSetExternalControllerVariable.cpp
    Controllers/Actions/Tr2ActionSetExternalControllerVariable.h
    Controllers/Actions/Tr2ActionSetExternalControllerVariable_Blue.cpp
    Controllers/Actions/Tr2ActionSetShaderOption.cpp
    Controllers/Actions/Tr2ActionSetShaderOption.h
    Controllers/Actions/Tr2ActionSetShaderOption_Blue.cpp
    Controllers/Actions/Tr2ActionSetValue.cpp
    Controllers/Actions/Tr2ActionSetValue.h
    Controllers/Actions/Tr2ActionSetValue_Blue.cpp
    Controllers/Actions/Tr2ActionSpawnParticles.cpp
    Controllers/Actions/Tr2ActionSpawnParticles.h
    Controllers/Actions/Tr2ActionSpawnParticles_Blue.cpp
    Controllers/Finalizers/ITr2StateMachineStateFinalizer.h
    Controllers/Finalizers/Tr2SyncToAnimation.cpp
    Controllers/Finalizers/Tr2SyncToAnimation.h
    Controllers/Finalizers/Tr2SyncToAnimation_Blue.cpp
    Controllers/ITr2Controller.h
    Controllers/ITr2ControllerOwner.h
    Controllers/Tr2BindingPoint.cpp
    Controllers/Tr2BindingPoint.h
    Controllers/Tr2Controller.cpp
    Controllers/Tr2Controller.h
    Controllers/Tr2Controller_Blue.cpp
    Controllers/Tr2ControllerEventHandler.cpp
    Controllers/Tr2ControllerEventHandler.h
    Controllers/Tr2ControllerEventHandler_Blue.cpp
    Controllers/Tr2ControllerExpression.cpp
    Controllers/Tr2ControllerExpression.h
    Controllers/Tr2ControllerFloatVariable.cpp
    Controllers/Tr2ControllerFloatVariable.h
    Controllers/Tr2ControllerFloatVariable_Blue.cpp
    Controllers/Tr2ControllerReference.cpp
    Controllers/Tr2ControllerReference.h
    Controllers/Tr2ControllerReference_Blue.cpp
    Controllers/Tr2StateMachine.cpp
    Controllers/Tr2StateMachine.h
    Controllers/Tr2StateMachine_Blue.cpp
    Controllers/Tr2StateMachineState.cpp
    Controllers/Tr2StateMachineState.h
    Controllers/Tr2StateMachineState_Blue.cpp
    Controllers/Tr2StateMachineTransition.cpp
    Controllers/Tr2StateMachineTransition.h
    Controllers/Tr2StateMachineTransition_Blue.cpp
    Controllers/Tr2TimelineController.cpp
    Controllers/Tr2TimelineController.h
    Controllers/Tr2TimelineController_Blue.cpp
    Curves/Fader/Tr2ScalarFader.cpp
    Curves/Fader/Tr2ScalarFader.h
    Curves/Fader/Tr2ScalarFader_Blue.cpp
    Curves/ITr2SampledCurve.h
    Curves/Tr2BoneMatrixCurve.cpp
    Curves/Tr2BoneMatrixCurve.h
    Curves/Tr2BoneMatrixCurve_Blue.cpp
    Curves/Tr2CurveColor.cpp
    Curves/Tr2CurveColor.h
    Curves/Tr2CurveColor_Blue.cpp
    Curves/Tr2CurveColorMixer.cpp
    Curves/Tr2CurveColorMixer.h
    Curves/Tr2CurveColorMixer_Blue.cpp
    Curves/Tr2CurveCombiner.cpp
    Curves/Tr2CurveCombiner.h
    Curves/Tr2CurveCombiner_Blue.cpp
    Curves/Tr2CurveConstant.cpp
    Curves/Tr2CurveConstant.h
    Curves/Tr2CurveConstant_Blue.cpp
    Curves/Tr2CurveEulerRotation.cpp
    Curves/Tr2CurveEulerRotation.h
    Curves/Tr2CurveEulerRotation_Blue.cpp
    Curves/Tr2CurveEulerRotationExpression.cpp
    Curves/Tr2CurveEulerRotationExpression.h
    Curves/Tr2CurveEulerRotationExpression_Blue.cpp
    Curves/Tr2CurveQuaternion.cpp
    Curves/Tr2CurveQuaternion.h
    Curves/Tr2CurveQuaternion_Blue.cpp
    Curves/Tr2CurveRandomAxisRotation.cpp
    Curves/Tr2CurveRandomAxisRotation.h
    Curves/Tr2CurveRandomAxisRotation_Blue.cpp
    Curves/Tr2CurveScalar.cpp
    Curves/Tr2CurveScalar.h
    Curves/Tr2CurveScalar_Blue.cpp
    Curves/Tr2CurveSegmentSearch.h
    Curves/Tr2CurveScalarExpression.cpp
    Curves/Tr2CurveScalarExpression.h
    Curves/Tr2CurveScalarExpression_Blue.cpp
    Curves/Tr2CurveVector2.cpp
    Curves/Tr2CurveVector2.h
    Curves/Tr2CurveVector2_Blue.cpp
    Curves/Tr2CurveVector3.cpp
    Curves/Tr2CurveVector3.h
    Curves/Tr2CurveVector3_Blue.cpp
    Curves/Tr2CurveVector3Expression.cpp
    Curves/Tr2CurveVector3Expression.h
    Curves/Tr2CurveVector3Expression_Blue.cpp
    Curves/Tr2CurveVector3Lerp.cpp
    Curves/Tr2CurveVector3Lerp.h
    Curves/Tr2CurveVector3Lerp_Blue.cpp
    Curves/Tr2DistanceTracker.cpp
    Curves/Tr2DistanceTracker.h
    Curves/Tr2DistanceTracker_Blue.cpp
    Curves/Tr2FollowCurve.cpp
    Curves/Tr2FollowCurve.h
    Curves/Tr2FollowCurve_Blue.cpp
    Curves/Tr2FollowCurveKey.cpp
    Curves/Tr2FollowCurveKey.h
    Curves/Tr2FollowCurveKey_Blue.cpp
    Curves/Tr2QuaternionLerpCurve.cpp
    Curves/Tr2QuaternionLerpCurve.h
    Curves/Tr2QuaternionLerpCurve_Blue.cpp
    Curves/Tr2RotationAdapter.cpp
    Curves/Tr2RotationAdapter.h
    Curves/Tr2RotationAdapter_Blue.cpp
    Curves/Tr2ScalarExprKeyCurve.cpp
    Curves/Tr2ScalarExprKeyCurve.h
    Curves/Tr2ScalarExprKeyCurve_Blue.cpp
    Curves/Tr2TranslationAdapter.cpp
    Curves/Tr2TranslationAdapter.h
    Curves/Tr2TranslationAdapter_Blue.cpp
    Curves/TriCurveSampler.cpp
    Curves/TriCurveSampler.h
    Curves/TriCurveSet.cpp
    Curves/TriCurveSet.h
    Curves/TriCurveSet_Blue.cpp
    Curves/TriEventCurve.cpp
    Curves/TriEventCurve.h
    Curves/TriEventCurve_Blue.cpp
    Curves/TriEventKey.cpp
    Curves/TriEventKey.h
    Curves/TriEventKey_Blue.cpp
    Eve/Renderable/Stretch/EveFiringEffectElementContainer.cpp
    Eve/Renderable/Stretch/EveFiringEffectElementContainer.h
    Eve/Renderable/Stretch/EveFiringEffectElementContainer_Blue.cpp
    Eve/Renderable/Stretch/EveLocalPositionCurve.cpp
    Eve/Renderable/Stretch/EveLocalPositionCurve.h
    Eve/Renderable/Stretch/EveLocalPositionCurve_Blue.cpp
    Eve/Renderable/Stretch/EveRemotePositionCurve.cpp
    Eve/Renderable/Stretch/EveRemotePositionCurve.h
    Eve/Renderable/Stretch/EveRemotePositionCurve_Blue.cpp
    Eve/Renderable/Stretch/EveStretch.cpp
    Eve/Renderable/Stretch/EveStretch.h
    Eve/Renderable/Stretch/EveStretch2.cpp
    Eve/Renderable/Stretch/EveStretch2.h
    Eve/Renderable/Stretch/EveStretch2_Blue.cpp
    Eve/Renderable/Stretch/EveStretch3.cpp
    Eve/Renderable/Stretch/EveStretch3.h
    Eve/Renderable/Stretch/EveStretch3_Blue.cpp
    Eve/Renderable/Stretch/EveStretch_Blue.cpp
    Eve/Renderable/EveSceneStaticParticles.cpp
    Eve/Renderable/EveSceneStaticParticles.h
    Eve/Renderable/EveSceneStaticParticles_Blue.cpp
    Eve/SpaceObject/Attachments/Sets/EveBannerSet.cpp
    Eve/SpaceObject/Attachments/Sets/EveBannerSet.h
    Eve/SpaceObject/Attachments/Sets/EveBannerSet_Blue.cpp
    Eve/SpaceObject/Attachments/Sets/EveHazeSet.cpp
    Eve/SpaceObject/Attachments/Sets/EveHazeSet.h
    Eve/SpaceObject/Attachments/Sets/EveHazeSet_Blue.cpp
    Eve/SpaceObject/Attachments/Sets/EveHazeSetItem.cpp
    Eve/SpaceObject/Attachments/Sets/EveHazeSetItem.h
    Eve/SpaceObject/Attachments/Sets/EveHazeSetItem_Blue.cpp
    Eve/SpaceObject/Attachments/Sets/EvePlaneSet.cpp
    Eve/SpaceObject/Attachments/Sets/EvePlaneSet.h
    Eve/SpaceObject/Attachments/Sets/EvePlaneSet_Blue.cpp
    Eve/SpaceObject/Attachments/Sets/EvePlaneSetItem.cpp
    Eve/SpaceObject/Attachments/Sets/EvePlaneSetItem.h
    Eve/SpaceObject/Attachments/Sets/EvePlaneSetItem_Blue.cpp
    Eve/SpaceObject/Attachments/Sets/EveSpaceObjectAttachmentUtils.cpp
    Eve/SpaceObject/Attachments/Sets/EveSpaceObjectAttachmentUtils.h
    Eve/SpaceObject/Attachments/Sets/EveSpotlightSet.cpp
    Eve/SpaceObject/Attachments/Sets/EveSpotlightSet.h
    Eve/SpaceObject/Attachments/Sets/EveSpotlightSet_Blue.cpp
    Eve/SpaceObject/Attachments/Sets/EveSpotlightSetItem.cpp
    Eve/SpaceObject/Attachments/Sets/EveSpotlightSetItem.h
    Eve/SpaceObject/Attachments/Sets/EveSpotlightSetItem_Blue.cpp
    Eve/SpaceObject/Attachments/Sets/EveSpriteLineSet.cpp
    Eve/SpaceObject/Attachments/Sets/EveSpriteLineSet.h
    Eve/SpaceObject/Attachments/Sets/EveSpriteLineSet_Blue.cpp
    Eve/SpaceObject/Attachments/Sets/EveSpriteLineSetItem.cpp
    Eve/SpaceObject/Attachments/Sets/EveSpriteLineSetItem.h
    Eve/SpaceObject/Attachments/Sets/EveSpriteLineSetItem_Blue.cpp
    Eve/SpaceObject/Attachments/Sets/EveSpriteSet.cpp
    Eve/SpaceObject/Attachments/Sets/EveSpriteSet.h
    Eve/SpaceObject/Attachments/Sets/EveSpriteSet_Blue.cpp
    Eve/SpaceObject/Attachments/Sets/EveSpriteSetItem.cpp
    Eve/SpaceObject/Attachments/Sets/EveSpriteSetItem.h
    Eve/SpaceObject/Attachments/Sets/EveSpriteSetItem_Blue.cpp
    Eve/SpaceObject/Attachments/Sets/IEveSpaceObjectAttachment.h
    Eve/SpaceObject/Attachments/Sets/IEveSpaceObjectAttachmentOwner.h
    Eve/SpaceObject/Attachments/EveBoosterSet2.cpp
    Eve/SpaceObject/Attachments/EveBoosterSet2.h
    Eve/SpaceObject/Attachments/EveBoosterSet2_Blue.cpp
    Eve/SpaceObject/Attachments/EveDamageOverlay.cpp
    Eve/SpaceObject/Attachments/EveDamageOverlay.h
    Eve/SpaceObject/Attachments/EveDamageOverlay_Blue.cpp
    Eve/SpaceObject/Attachments/EveImpactOverlay.cpp
    Eve/SpaceObject/Attachments/EveImpactOverlay.h
    Eve/SpaceObject/Attachments/EveImpactOverlay_Blue.cpp
    Eve/SpaceObject/Attachments/EveMeshOverlayEffect.cpp
    Eve/SpaceObject/Attachments/EveMeshOverlayEffect.h
    Eve/SpaceObject/Attachments/EveMeshOverlayEffect_Blue.cpp
    Eve/SpaceObject/Attachments/EveSpaceObjectDecal.cpp
    Eve/SpaceObject/Attachments/EveSpaceObjectDecal.h
    Eve/SpaceObject/Attachments/EveSpaceObjectDecal_Blue.cpp
    Eve/SpaceObject/Attachments/EveTrailsSet.cpp
    Eve/SpaceObject/Attachments/EveTrailsSet.h
    Eve/SpaceObject/Attachments/EveTrailsSet_Blue.cpp
    Eve/SpaceObject/Children/Behaviors/Allign.cpp
    Eve/SpaceObject/Children/Behaviors/Allign.h
    Eve/SpaceObject/Children/Behaviors/Allign_Blue.cpp
    Eve/SpaceObject/Children/Behaviors/ApproachGroup.cpp
    Eve/SpaceObject/Children/Behaviors/ApproachGroup.h
    Eve/SpaceObject/Children/Behaviors/ApproachGroup_Blue.cpp
    Eve/SpaceObject/Children/Behaviors/BackAndForth.cpp
    Eve/SpaceObject/Children/Behaviors/BackAndForth.h
    Eve/SpaceObject/Children/Behaviors/BackAndForth_Blue.cpp
    Eve/SpaceObject/Children/Behaviors/BehaviorGroup.cpp
    Eve/SpaceObject/Children/Behaviors/BehaviorGroup.h
    Eve/SpaceObject/Children/Behaviors/BehaviorGroup_Blue.cpp
    Eve/SpaceObject/Children/Behaviors/BehaviorGroupBooster.cpp
    Eve/SpaceObject/Children/Behaviors/BehaviorGroupBooster.h
    Eve/SpaceObject/Children/Behaviors/BehaviorGroupBooster_Blue.cpp
    Eve/SpaceObject/Children/Behaviors/CollisionAvoidance.cpp
    Eve/SpaceObject/Children/Behaviors/CollisionAvoidance.h
    Eve/SpaceObject/Children/Behaviors/CollisionAvoidance_Blue.cpp
    Eve/SpaceObject/Children/Behaviors/DroneAgent.h
    Eve/SpaceObject/Children/Behaviors/DroneAvoidance.cpp
    Eve/SpaceObject/Children/Behaviors/DroneAvoidance.h
    Eve/SpaceObject/Children/Behaviors/DroneAvoidance_Blue.cpp
    Eve/SpaceObject/Children/Behaviors/EveKDdroneManagementTree.cpp
    Eve/SpaceObject/Children/Behaviors/EveKDdroneManagementTree.h
    Eve/SpaceObject/Children/Behaviors/EveKDdroneManagementTree_Blue.cpp
    Eve/SpaceObject/Children/Behaviors/FollowASpline.cpp
    Eve/SpaceObject/Children/Behaviors/FollowASpline.h
    Eve/SpaceObject/Children/Behaviors/FollowASpline_Blue.cpp
    Eve/SpaceObject/Children/Behaviors/Formation.cpp
    Eve/SpaceObject/Children/Behaviors/Formation.h
    Eve/SpaceObject/Children/Behaviors/Formation_Blue.cpp
    Eve/SpaceObject/Children/Behaviors/IBehavior.h
    Eve/SpaceObject/Children/Behaviors/InclusionVolume.cpp
    Eve/SpaceObject/Children/Behaviors/InclusionVolume.h
    Eve/SpaceObject/Children/Behaviors/InclusionVolume_Blue.cpp
    Eve/SpaceObject/Children/Behaviors/Inertia.cpp
    Eve/SpaceObject/Children/Behaviors/Inertia.h
    Eve/SpaceObject/Children/Behaviors/Inertia_Blue.cpp
    Eve/SpaceObject/Children/Behaviors/PlayFX.cpp
    Eve/SpaceObject/Children/Behaviors/PlayFX.h
    Eve/SpaceObject/Children/Behaviors/PlayFX_Blue.cpp
    Eve/SpaceObject/Children/Behaviors/ProcessLifetime.cpp
    Eve/SpaceObject/Children/Behaviors/ProcessLifetime.h
    Eve/SpaceObject/Children/Behaviors/ProcessLifetime_Blue.cpp
    Eve/SpaceObject/Children/Behaviors/SeekTarget.cpp
    Eve/SpaceObject/Children/Behaviors/SeekTarget.h
    Eve/SpaceObject/Children/Behaviors/SeekTarget_Blue.cpp
    Eve/SpaceObject/Children/Behaviors/SpawnDrones.cpp
    Eve/SpaceObject/Children/Behaviors/SpawnDrones.h
    Eve/SpaceObject/Children/Behaviors/SpawnDrones_Blue.cpp
    Eve/SpaceObject/Children/Behaviors/SplineTunnelGroup.cpp
    Eve/SpaceObject/Children/Behaviors/SplineTunnelGroup.h
    Eve/SpaceObject/Children/Behaviors/SplineTunnelGroup_Blue.cpp
    Eve/SpaceObject/Children/Behaviors/Wander.cpp
    Eve/SpaceObject/Children/Behaviors/Wander.h
    Eve/SpaceObject/Children/Behaviors/Wander_Blue.cpp
    Eve/SpaceObject/Children/LineSetPaths/EveBezierCurve.cpp
    Eve/SpaceObject/Children/LineSetPaths/EveBezierCurve.h
    Eve/SpaceObject/Children/LineSetPaths/EveBezierCurve_Blue.cpp
    Eve/SpaceObject/Children/LineSetPaths/EveCircle.cpp
    Eve/SpaceObject/Children/LineSetPaths/EveCircle.h
    Eve/SpaceObject/Children/LineSetPaths/EveCircle_Blue.cpp
    Eve/SpaceObject/Children/LineSetPaths/EveLineChildContainer.cpp
    Eve/SpaceObject/Children/LineSetPaths/EveLineChildContainer.h
    Eve/SpaceObject/Children/LineSetPaths/EveLineChildContainer_Blue.cpp
    Eve/SpaceObject/Children/LineSetPaths/IEveLineSetPath.h
    Eve/SpaceObject/Children/ProceduralContainer/EveChildProceduralContainer.cpp
    Eve/SpaceObject/Children/ProceduralContainer/EveChildProceduralContainer.h
    Eve/SpaceObject/Children/ProceduralContainer/EveChildProceduralContainer_Blue.cpp
    Eve/SpaceObject/Children/ProceduralContainer/SelectionMethods/EveProceduralMethodAttributeMap.cpp
    Eve/SpaceObject/Children/ProceduralContainer/SelectionMethods/EveProceduralMethodAttributeMap.h
    Eve/SpaceObject/Children/ProceduralContainer/SelectionMethods/EveProceduralMethodAttributeMapParameter.cpp
    Eve/SpaceObject/Children/ProceduralContainer/SelectionMethods/EveProceduralMethodAttributeMapParameter.h
    Eve/SpaceObject/Children/ProceduralContainer/SelectionMethods/EveProceduralMethodAttributeMapParameter_Blue.cpp
    Eve/SpaceObject/Children/ProceduralContainer/SelectionMethods/EveProceduralMethodAttributeMap_Blue.cpp
    Eve/SpaceObject/Children/ProceduralContainer/SelectionMethods/EveProceduralMethodCycling.cpp
    Eve/SpaceObject/Children/ProceduralContainer/SelectionMethods/EveProceduralMethodCycling.h
    Eve/SpaceObject/Children/ProceduralContainer/SelectionMethods/EveProceduralMethodCyclingParameter.cpp
    Eve/SpaceObject/Children/ProceduralContainer/SelectionMethods/EveProceduralMethodCyclingParameter.h
    Eve/SpaceObject/Children/ProceduralContainer/SelectionMethods/EveProceduralMethodCyclingParameter_Blue.cpp
    Eve/SpaceObject/Children/ProceduralContainer/SelectionMethods/EveProceduralMethodCycling_Blue.cpp
    Eve/SpaceObject/Children/ProceduralContainer/SelectionMethods/EveProceduralMethodRandom.cpp
    Eve/SpaceObject/Children/ProceduralContainer/SelectionMethods/EveProceduralMethodRandom.h
    Eve/SpaceObject/Children/ProceduralContainer/SelectionMethods/EveProceduralMethodRandomParameter.cpp
    Eve/SpaceObject/Children/ProceduralContainer/SelectionMethods/EveProceduralMethodRandomParameter.h
    Eve/SpaceObject/Children/ProceduralContainer/SelectionMethods/EveProceduralMethodRandomParameter_Blue.cpp
    Eve/SpaceObject/Children/ProceduralContainer/SelectionMethods/EveProceduralMethodRandom_Blue.cpp
    Eve/SpaceObject/Children/ProceduralContainer/SelectionMethods/EveProceduralMethodThresholdParameter.cpp
    Eve/SpaceObject/Children/ProceduralContainer/SelectionMethods/EveProceduralMethodThresholdParameter.h
    Eve/SpaceObject/Children/ProceduralContainer/SelectionMethods/EveProceduralMethodThresholdParameter_Blue.cpp
    Eve/SpaceObject/Children/ProceduralContainer/SelectionMethods/EveProceduralMethodThresholds.cpp
    Eve/SpaceObject/Children/ProceduralContainer/SelectionMethods/EveProceduralMethodThresholds.h
    Eve/SpaceObject/Children/ProceduralContainer/SelectionMethods/EveProceduralMethodThresholds_Blue.cpp
    Eve/SpaceObject/Children/ProceduralContainer/SelectionMethods/IEveProceduralSelectionMethod.h
    Eve/SpaceObject/Children/SmartLightSets/attributeModifiers/EveSmartLightAttributeModifierBucket.cpp
    Eve/SpaceObject/Children/SmartLightSets/attributeModifiers/EveSmartLightAttributeModifierBucket.h
    Eve/SpaceObject/Children/SmartLightSets/attributeModifiers/EveSmartLightAttributeModifierBucket_Blue.cpp
    Eve/SpaceObject/Children/SmartLightSets/attributeModifiers/EveSmartLightAttributeModifierCameraDependency.cpp
    Eve/SpaceObject/Children/SmartLightSets/attributeModifiers/EveSmartLightAttributeModifierCameraDependency.h
    Eve/SpaceObject/Children/SmartLightSets/attributeModifiers/EveSmartLightAttributeModifierCameraDependency_Blue.cpp
    Eve/SpaceObject/Children/SmartLightSets/attributeModifiers/EveSmartLightAttributeModifierControllerVariableListener.cpp
    Eve/SpaceObject/Children/SmartLightSets/attributeModifiers/EveSmartLightAttributeModifierControllerVariableListener.h
    Eve/SpaceObject/Children/SmartLightSets/attributeModifiers/EveSmartLightAttributeModifierControllerVariableListener_Blue.cpp
    Eve/SpaceObject/Children/SmartLightSets/attributeModifiers/EveSmartLightAttributeModifierExpressionBucket.cpp
    Eve/SpaceObject/Children/SmartLightSets/attributeModifiers/EveSmartLightAttributeModifierExpressionBucket.h
    Eve/SpaceObject/Children/SmartLightSets/attributeModifiers/EveSmartLightAttributeModifierExpressionBucket_Blue.cpp
    Eve/SpaceObject/Children/SmartLightSets/attributeModifiers/EveSmartLightAttributeModifierNoise.cpp
    Eve/SpaceObject/Children/SmartLightSets/attributeModifiers/EveSmartLightAttributeModifierNoise.h
    Eve/SpaceObject/Children/SmartLightSets/attributeModifiers/EveSmartLightAttributeModifierNoise_Blue.cpp
    Eve/SpaceObject/Children/SmartLightSets/attributeModifiers/EveSmartLightAttributeModifierColor.cpp
    Eve/SpaceObject/Children/SmartLightSets/attributeModifiers/EveSmartLightAttributeModifierColor.h
    Eve/SpaceObject/Children/SmartLightSets/attributeModifiers/EveSmartLightAttributeModifierColor_Blue.cpp
    Eve/SpaceObject/Children/SmartLightSets/attributeModifiers/EveSmartLightBaseAttributeModifier.cpp
    Eve/SpaceObject/Children/SmartLightSets/attributeModifiers/EveSmartLightBaseAttributeModifier.h
    Eve/SpaceObject/Children/SmartLightSets/attributeModifiers/EveSmartLightBaseAttributeModifier_Blue.cpp
    Eve/SpaceObject/Children/SmartLightSets/attributeModifiers/IEveSmartLightGroupAttributeModifier.h
    Eve/SpaceObject/Children/SmartLightSets/EveSmartLightBaseGroup.cpp
    Eve/SpaceObject/Children/SmartLightSets/EveSmartLightBaseGroup_Blue.cpp
    Eve/SpaceObject/Children/SmartLightSets/EveSmartLightBaseGroup.h
    Eve/SpaceObject/Children/SmartLightSets/EveSmartLightColorShareGroup.cpp
    Eve/SpaceObject/Children/SmartLightSets/EveSmartLightColorShareGroup_Blue.cpp
    Eve/SpaceObject/Children/SmartLightSets/EveSmartLightColorShareGroup.h
    Eve/SpaceObject/Children/SmartLightSets/EveSmartLightMesh_Blue.cpp
    Eve/SpaceObject/Children/SmartLightSets/EveSmartLightMesh.h
    Eve/SpaceObject/Children/SmartLightSets/EveSmartLightMesh.cpp
    Eve/SpaceObject/Children/SmartLightSets/EveSmartLightPointLight_Blue.cpp
    Eve/SpaceObject/Children/SmartLightSets/EveSmartLightPointLight.h
    Eve/SpaceObject/Children/SmartLightSets/EveSmartLightPointLight.cpp
    Eve/SpaceObject/Children/SmartLightSets/EveChildSmartLightSet.h
    Eve/SpaceObject/Children/SmartLightSets/EveChildSmartLightSet_Blue.cpp
    Eve/SpaceObject/Children/SmartLightSets/EveChildSmartLightSet.cpp
    Eve/SpaceObject/Children/SmartLightSets/EveSmartLightSpotLight_Blue.cpp
    Eve/SpaceObject/Children/SmartLightSets/EveSmartLightSpotLight.h
    Eve/SpaceObject/Children/SmartLightSets/EveSmartLightSpotLight.cpp
    Eve/SpaceObject/Children/SmartLightSets/EveSmartLightQuad_Blue.cpp
    Eve/SpaceObject/Children/SmartLightSets/EveSmartLightQuad.h
    Eve/SpaceObject/Children/SmartLightSets/EveSmartLightQuad.cpp
    Eve/SpaceObject/Children/SmartLightSets/IEveSmartLightGroup.h
    Eve/SpaceObject/Children/SocketParameters/EveSocketParameter.cpp
    Eve/SpaceObject/Children/SocketParameters/EveSocketParameter.h
    Eve/SpaceObject/Children/SocketParameters/EveSocketParameter_Blue.cpp
    Eve/SpaceObject/Children/SocketParameters/IEveSocketParameter.h
    Eve/SpaceObject/Children/TransformModifiers/EveChildModifierAttachToBone.cpp
    Eve/SpaceObject/Children/TransformModifiers/EveChildModifierAttachToBone.h
    Eve/SpaceObject/Children/TransformModifiers/EveChildModifierAttachToBone_Blue.cpp
    Eve/SpaceObject/Children/TransformModifiers/EveChildModifierBillboard2D.cpp
    Eve/SpaceObject/Children/TransformModifiers/EveChildModifierBillboard2D.h
    Eve/SpaceObject/Children/TransformModifiers/EveChildModifierBillboard2D_Blue.cpp
    Eve/SpaceObject/Children/TransformModifiers/EveChildModifierBillboard3D.cpp
    Eve/SpaceObject/Children/TransformModifiers/EveChildModifierBillboard3D.h
    Eve/SpaceObject/Children/TransformModifiers/EveChildModifierBillboard3D_Blue.cpp
    Eve/SpaceObject/Children/TransformModifiers/EveChildModifierBooster.cpp
    Eve/SpaceObject/Children/TransformModifiers/EveChildModifierBooster.h
    Eve/SpaceObject/Children/TransformModifiers/EveChildModifierBooster_Blue.cpp
    Eve/SpaceObject/Children/TransformModifiers/EveChildModifierCameraOrientedRotationConstrained.cpp
    Eve/SpaceObject/Children/TransformModifiers/EveChildModifierCameraOrientedRotationConstrained.h
    Eve/SpaceObject/Children/TransformModifiers/EveChildModifierCameraOrientedRotationConstrained_Blue.cpp
    Eve/SpaceObject/Children/TransformModifiers/EveChildModifierHalo.cpp
    Eve/SpaceObject/Children/TransformModifiers/EveChildModifierHalo.h
    Eve/SpaceObject/Children/TransformModifiers/EveChildModifierHalo_Blue.cpp
    Eve/SpaceObject/Children/TransformModifiers/EveChildModifierHaloInverted.cpp
    Eve/SpaceObject/Children/TransformModifiers/EveChildModifierHaloInverted.h
    Eve/SpaceObject/Children/TransformModifiers/EveChildModifierHaloInverted_Blue.cpp
    Eve/SpaceObject/Children/TransformModifiers/EveChildModifierSRT.cpp
    Eve/SpaceObject/Children/TransformModifiers/EveChildModifierSRT.h
    Eve/SpaceObject/Children/TransformModifiers/EveChildModifierSRT_Blue.cpp
    Eve/SpaceObject/Children/TransformModifiers/EveChildModifierStretch.cpp
    Eve/SpaceObject/Children/TransformModifiers/EveChildModifierStretch.h
    Eve/SpaceObject/Children/TransformModifiers/EveChildModifierStretch_Blue.cpp
    Eve/SpaceObject/Children/TransformModifiers/EveChildModifierTransformCommon.h
    Eve/SpaceObject/Children/TransformModifiers/EveChildModifierTranslateWithCamera.cpp
    Eve/SpaceObject/Children/TransformModifiers/EveChildModifierTranslateWithCamera.h
    Eve/SpaceObject/Children/TransformModifiers/EveChildModifierTranslateWithCamera_Blue.cpp
    Eve/SpaceObject/Children/TransformModifiers/IEveChildTransformModifier.h
    Eve/SpaceObject/Children/EveChildAudio_Blue.cpp
    Eve/SpaceObject/Children/EveChildAudio.cpp
    Eve/SpaceObject/Children/EveChildAudio.h
    Eve/SpaceObject/Children/EveChildBehaviorSystem.cpp
    Eve/SpaceObject/Children/EveChildBehaviorSystem.h
    Eve/SpaceObject/Children/EveChildBehaviorSystem_Blue.cpp
    Eve/SpaceObject/Children/EveChildBoosterSet.cpp
    Eve/SpaceObject/Children/EveChildBoosterSet.h
    Eve/SpaceObject/Children/EveChildBoosterSet_Blue.cpp
    Eve/SpaceObject/Children/EveChildBulletStorm.cpp
    Eve/SpaceObject/Children/EveChildBulletStorm.h
    Eve/SpaceObject/Children/EveChildBulletStorm_Blue.cpp
    Eve/SpaceObject/Children/EveChildCloud.cpp
    Eve/SpaceObject/Children/EveChildCloud.h
    Eve/SpaceObject/Children/EveChildCloud_Blue.cpp
    Eve/SpaceObject/Children/EveChildCloud2.cpp
    Eve/SpaceObject/Children/EveChildCloud2.h
    Eve/SpaceObject/Children/EveChildCloud2_Blue.cpp
    Eve/SpaceObject/Children/EveChildContainer.cpp
    Eve/SpaceObject/Children/EveChildContainer.h
    Eve/SpaceObject/Children/EveChildContainer_Blue.cpp
    Eve/SpaceObject/Children/EveChildEffectPropagator.cpp
    Eve/SpaceObject/Children/EveChildEffectPropagator.h
    Eve/SpaceObject/Children/EveChildEffectPropagator_Blue.cpp
    Eve/SpaceObject/Children/EveChildFogVolume.cpp
    Eve/SpaceObject/Children/EveChildFogVolume.h
    Eve/SpaceObject/Children/EveChildFogVolume_Blue.cpp
    Eve/SpaceObject/Children/EveChildLightingOverride.cpp
    Eve/SpaceObject/Children/EveChildLightingOverride.h
    Eve/SpaceObject/Children/EveChildLightingOverride_Blue.cpp
    Eve/SpaceObject/Children/EveChildPostProcessVolume.cpp
    Eve/SpaceObject/Children/EveChildPostProcessVolume.h
    Eve/SpaceObject/Children/EveChildPostProcessVolume_Blue.cpp
    Eve/SpaceObject/Children/EveChildExplosion.cpp
    Eve/SpaceObject/Children/EveChildExplosion.h
    Eve/SpaceObject/Children/EveChildExplosion_Blue.cpp
    Eve/SpaceObject/Children/EveChildInheritProperties.cpp
    Eve/SpaceObject/Children/EveChildInheritProperties.h
    Eve/SpaceObject/Children/EveChildInheritProperties_Blue.cpp
    Eve/SpaceObject/Children/EveChildInstanceContainer.cpp
    Eve/SpaceObject/Children/EveChildInstanceContainer.h
    Eve/SpaceObject/Children/EveChildInstanceContainer_Blue.cpp
    Eve/SpaceObject/Children/EveChildInstanceMeshRenderer.cpp
    Eve/SpaceObject/Children/EveChildInstanceMeshRenderer.h
    Eve/SpaceObject/Children/EveChildInstanceMeshRenderer_Blue.cpp
    Eve/SpaceObject/Children/EveChildInstancedMeshes.cpp
    Eve/SpaceObject/Children/EveChildInstancedMeshes.h
    Eve/SpaceObject/Children/EveChildInstancedMeshes_Blue.cpp
    Eve/SpaceObject/Children/EveChildLineSet.cpp
    Eve/SpaceObject/Children/EveChildLineSet.h
    Eve/SpaceObject/Children/EveChildLineSet_Blue.cpp
    Eve/SpaceObject/Children/EveChildLink.cpp
    Eve/SpaceObject/Children/EveChildLink.h
    Eve/SpaceObject/Children/EveChildLink_Blue.cpp
    Eve/SpaceObject/Children/EveChildMesh.cpp
    Eve/SpaceObject/Children/EveChildMesh.h
    Eve/SpaceObject/Children/EveChildMesh_Blue.cpp
    Eve/SpaceObject/Children/EveChildPartData.cpp
    Eve/SpaceObject/Children/EveChildPartData.h
    Eve/SpaceObject/Children/EveChildPartData_Blue.cpp
    Eve/SpaceObject/Children/EveChildParticleSphere.cpp
    Eve/SpaceObject/Children/EveChildParticleSphere.h
    Eve/SpaceObject/Children/EveChildParticleSphere_Blue.cpp
    Eve/SpaceObject/Children/EveChildParticleSystem.cpp
    Eve/SpaceObject/Children/EveChildParticleSystem.h
    Eve/SpaceObject/Children/EveChildParticleSystem_Blue.cpp
    Eve/SpaceObject/Children/EveChildPlug.cpp
    Eve/SpaceObject/Children/EveChildPlug.h
    Eve/SpaceObject/Children/EveChildPlug_Blue.cpp
    Eve/SpaceObject/Children/EveChildQuad.cpp
    Eve/SpaceObject/Children/EveChildQuad.h
    Eve/SpaceObject/Children/EveChildQuad_Blue.cpp
    Eve/SpaceObject/Children/EveChildRef.cpp
    Eve/SpaceObject/Children/EveChildRef.h
    Eve/SpaceObject/Children/EveChildRef_Blue.cpp
    Eve/SpaceObject/Children/EveChildSocket.cpp
    Eve/SpaceObject/Children/EveChildSocket.h
    Eve/SpaceObject/Children/EveChildSocket_Blue.cpp
    Eve/SpaceObject/Children/EveChildSpherePin.cpp
    Eve/SpaceObject/Children/EveChildSpherePin.h
    Eve/SpaceObject/Children/EveChildSpherePin_Blue.cpp
    Eve/SpaceObject/Children/EveChildTransform.cpp
    Eve/SpaceObject/Children/EveChildTransform.cpp
    Eve/SpaceObject/Children/EveChildTurret.cpp
    Eve/SpaceObject/Children/EveChildTurret.h
    Eve/SpaceObject/Children/EveChildTurret_Blue.cpp
    Eve/SpaceObject/Children/EveCloudEditableVolume.cpp
    Eve/SpaceObject/Children/EveCloudEditableVolume.h
    Eve/SpaceObject/Children/EveCloudEditableVolume_Blue.cpp
    Eve/SpaceObject/Children/EveModularObjectModifier.cpp
    Eve/SpaceObject/Children/EveModularObjectModifier.h
    Eve/SpaceObject/Children/EveModularObjectModifier_Blue.cpp
    Eve/SpaceObject/Children/EveSpaceObjectChild.cpp
    Eve/SpaceObject/Children/EveSpaceObjectChild.h
    Eve/SpaceObject/Children/EveSpaceObjectChild_Blue.cpp
    Eve/SpaceObject/Children/IEveEffectChildrenOwner.h
    Eve/SpaceObject/Children/IEveSpaceObjectChild.h
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionAttributeModifiers/EveDistributionModifierProcessLifetime.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionAttributeModifiers/EveDistributionModifierProcessLifetime.h
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionAttributeModifiers/EveDistributionModifierProcessLifetime_Blue.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionAttributeModifiers/EveDistributionModifierTransformOffset.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionAttributeModifiers/EveDistributionModifierTransformOffset.h
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionAttributeModifiers/EveDistributionModifierTransformOffset_Blue.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionAttributeModifiers/EveDistributionModifierScaleBySpaceObjectParent.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionAttributeModifiers/EveDistributionModifierScaleBySpaceObjectParent.h
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionAttributeModifiers/EveDistributionModifierScaleBySpaceObjectParent_Blue.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionAttributeModifiers/IEveDistributionModifier.h
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionPlacementGenerators/EveDistributionPlacementGeneratorLocators.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionPlacementGenerators/EveDistributionPlacementGeneratorLocators.h
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionPlacementGenerators/EveDistributionPlacementGeneratorLocators_Blue.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionPlacementGenerators/EveDistributionPlacementGeneratorParentLocators.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionPlacementGenerators/EveDistributionPlacementGeneratorParentLocators.h
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionPlacementGenerators/EveDistributionPlacementGeneratorParentLocators_Blue.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionPlacementGenerators/EveDistributionPlacementGeneratorVolume.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionPlacementGenerators/EveDistributionPlacementGeneratorVolume.h
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionPlacementGenerators/EveDistributionPlacementGeneratorVolume_Blue.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionPlacementGenerators/IEveDistributionPlacementGenerators.h
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionSpawners/EveDistributionSpawnerBurst.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionSpawners/EveDistributionSpawnerBurst.h
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionSpawners/EveDistributionSpawnerBurst_Blue.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionSpawners/EveDistributionSpawnerInterval.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionSpawners/EveDistributionSpawnerInterval.h
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionSpawners/EveDistributionSpawnerInterval_Blue.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionSpawners/EveDistributionSpawnerTriggerSnake.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionSpawners/EveDistributionSpawnerTriggerSnake.h
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionSpawners/EveDistributionSpawnerTriggerSnake_Blue.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionSpawners/EveDistributionSpawnerTriggerSphere.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionSpawners/EveDistributionSpawnerTriggerSphere.h
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionSpawners/EveDistributionSpawnerTriggerSphere_Blue.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionSpawners/EveDistributionSpawnerTriggerPlane.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionSpawners/EveDistributionSpawnerTriggerPlane.h
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionSpawners/EveDistributionSpawnerTriggerPlane_Blue.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionSpawners/EveDistributionSpawnerControllerTrigger.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionSpawners/EveDistributionSpawnerControllerTrigger.h
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionSpawners/EveDistributionSpawnerControllerTrigger_Blue.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionSpawners/IEveDistributionSpawner.h
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionSpawnModifiers/EveDistributionSpawnModifierRandomOffset.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionSpawnModifiers/EveDistributionSpawnModifierRandomOffset.h
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionSpawnModifiers/EveDistributionSpawnModifierRandomOffset_Blue.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionSpawnModifiers/EveDistributionSpawnModifierRandomRotation.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionSpawnModifiers/EveDistributionSpawnModifierRandomRotation.h
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionSpawnModifiers/EveDistributionSpawnModifierRandomRotation_Blue.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionSpawnModifiers/EveDistributionSpawnModifierRandomScale.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionSpawnModifiers/EveDistributionSpawnModifierRandomScale.h
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionSpawnModifiers/EveDistributionSpawnModifierRandomScale_Blue.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionSpawnModifiers/EveDistributionSpawnModifierLifeTimeOffset.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionSpawnModifiers/EveDistributionSpawnModifierLifeTimeOffset.h
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionSpawnModifiers/EveDistributionSpawnModifierLifeTimeOffset_Blue.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/DistributionSpawnModifiers/IEveDistributionSpawnModifier.h
    Eve/SpaceObject/Utils/EveDistributionMethods/EveBaseDistributionMethod.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/EveBaseDistributionMethod.h
    Eve/SpaceObject/Utils/EveDistributionMethods/EveBaseDistributionMethod_Blue.cpp
    Eve/SpaceObject/Utils/EveDistributionMethods/IEveDistributionMethod.h
    Eve/SpaceObject/Utils/fxAttributes/EveCameraFxAttributes.cpp
    Eve/SpaceObject/Utils/fxAttributes/EveCameraFxAttributes.h
    Eve/SpaceObject/Utils/fxAttributes/EveCameraFxAttributes_Blue.cpp
    Eve/SpaceObject/Utils/fxAttributes/EveSpaceObjectFxAttributes.cpp
    Eve/SpaceObject/Utils/fxAttributes/EveSpaceObjectFxAttributes.h
    Eve/SpaceObject/Utils/fxAttributes/EveSpaceObjectFxAttributes_Blue.cpp
    Eve/SpaceObject/Utils/fxAttributes/IEveFxAttribute.h
    Eve/SpaceObject/Utils/EveAudioOccluder.cpp
    Eve/SpaceObject/Utils/EveAudioOccluder.h
    Eve/SpaceObject/Utils/EveBoosterUtilities.cpp
    Eve/SpaceObject/Utils/EveBoosterUtilities.h
    Eve/SpaceObject/Utils/EveCustomMask.cpp
    Eve/SpaceObject/Utils/EveCustomMask.h
    Eve/SpaceObject/Utils/EveCustomMask_Blue.cpp
    Eve/SpaceObject/Utils/EveLocator2.cpp
    Eve/SpaceObject/Utils/EveLocator2.h
    Eve/SpaceObject/Utils/EveLocator2_Blue.cpp
    Eve/SpaceObject/Utils/EveLocatorSets.cpp
    Eve/SpaceObject/Utils/EveLocatorSets.h
    Eve/SpaceObject/Utils/EveLocatorSets_Blue.cpp
    Eve/SpaceObject/Utils/EveThrottleable.cpp
    Eve/SpaceObject/Utils/EveThrottleable.h
    Eve/SpaceObject/Utils/EveThrottleable_Blue.cpp
    Eve/SpaceObject/EveMissile.cpp
    Eve/SpaceObject/EveMissile.h
    Eve/SpaceObject/EveMissile_Blue.cpp
    Eve/SpaceObject/EveMissileWarhead.cpp
    Eve/SpaceObject/EveMissileWarhead.h
    Eve/SpaceObject/EveMissileWarhead_Blue.cpp
    Eve/SpaceObject/EveMobile.cpp
    Eve/SpaceObject/EveMobile.h
    Eve/SpaceObject/EveMobile_Blue.cpp
    Eve/SpaceObject/EveShip2.cpp
    Eve/SpaceObject/EveShip2.h
    Eve/SpaceObject/EveShip2_Blue.cpp
    Eve/SpaceObject/EveSpaceObject2.cpp
    Eve/SpaceObject/EveSpaceObject2.h
    Eve/SpaceObject/EveSpaceObject2_Blue.cpp
    Eve/SpaceObject/EveStation2.cpp
    Eve/SpaceObject/EveStation2.h
    Eve/SpaceObject/EveStation2_Blue.cpp
    Eve/SpaceObject/EveSwarm.cpp
    Eve/SpaceObject/EveSwarm.h
    Eve/SpaceObject/EveSwarm_Blue.cpp
    Eve/SpaceObjectFactory/EveSOF.cpp
    Eve/SpaceObjectFactory/EveSOF.h
    Eve/SpaceObjectFactory/EveSOF_Blue.cpp
    Eve/SpaceObjectFactory/EveSOFData.cpp
    Eve/SpaceObjectFactory/EveSOFData.h
    Eve/SpaceObjectFactory/EveSOFData_Blue.cpp
    Eve/SpaceObjectFactory/EveSOFData_Blue2.cpp
    Eve/SpaceObjectFactory/EveSOFDataMgr.cpp
    Eve/SpaceObjectFactory/EveSOFDataMgr.h
    Eve/SpaceObjectFactory/EveSOFDataMgr_Blue.cpp
    Eve/SpaceObjectFactory/EveSOFDNA.cpp
    Eve/SpaceObjectFactory/EveSOFDNA.h
    Eve/SpaceObjectFactory/EveSOFDNA_Blue.cpp
    Eve/SpaceObjectFactory/EveSOFUtils.cpp
    Eve/SpaceObjectFactory/EveSOFUtils.h
    Eve/Turret/EveTurretAiming.cpp
    Eve/Turret/EveTurretAiming.h
    Eve/Turret/EveTurretFiringFX.cpp
    Eve/Turret/EveTurretFiringFX.h
    Eve/Turret/EveTurretFiringFX_Blue.cpp
    Eve/Turret/EveTurretSet.cpp
    Eve/Turret/EveTurretSet.h
    Eve/Turret/EveTurretSet_Blue.cpp
    Eve/Turret/EveTurretTarget.cpp
    Eve/Turret/EveTurretTarget.h
    Eve/Turret/EveTurretTarget_Blue.cpp
    Eve/UI/EveConnector.cpp
    Eve/UI/EveConnector.h
    Eve/UI/EveConnector_Blue.cpp
    Eve/UI/EveCurveLineSet.cpp
    Eve/UI/EveCurveLineSet.h
    Eve/UI/EveCurveLineSet_Blue.cpp
    Eve/UI/EveLineContainer.cpp
    Eve/UI/EveLineContainer.h
    Eve/UI/EveLineContainer_Blue.cpp
    Eve/UI/EveLineSet.cpp
    Eve/UI/EveLineSet.h
    Eve/UI/EveLineSet_Blue.cpp
    Eve/UI/EveEllipseDefinition.cpp
    Eve/UI/EveEllipseDefinition.h
    Eve/UI/EveEllipseDefinition_Blue.cpp
    Eve/UI/EveEllipseSet.cpp
    Eve/UI/EveEllipseSet.h
    Eve/UI/EveEllipseSet_Blue.cpp
    Eve/UI/EveProjectBracket.cpp
    Eve/UI/EveProjectBracket.h
    Eve/UI/EveProjectBracket_Blue.cpp
    Eve/UI/EveSpherePin.cpp
    Eve/UI/EveSpherePin.h
    Eve/UI/EveSpherePin_Blue.cpp
    Eve/UI/EveSpherePinIndexTree.cpp
    Eve/UI/EveSpherePinIndexTree.h
    Eve/UI/EveTacticalOverlay.cpp
    Eve/UI/EveTacticalOverlay.h
    Eve/UI/EveTacticalOverlay_Blue.cpp
    Eve/UI/EveTacticalTrails.cpp
    Eve/UI/EveTacticalTrails.h
    Eve/UI/EveTacticalTrails_Blue.cpp
    Eve/UI/EveUiObject.cpp
    Eve/UI/EveUiObject.h
    Eve/UI/EveUiObject_Blue.cpp
    Eve/VirtualCamera/EveVirtualCamera.cpp
    Eve/VirtualCamera/EveVirtualCamera.h
    Eve/VirtualCamera/EveVirtualCamera_Blue.cpp
    Eve/VirtualCamera/EveVirtualCameraBehaviour.cpp
    Eve/VirtualCamera/EveVirtualCameraBehaviour.h
    Eve/VirtualCamera/EveVirtualCameraBehaviour_Blue.cpp
    Eve/VirtualCamera/EveVirtualCameraSystem.cpp
    Eve/VirtualCamera/EveVirtualCameraSystem.h
    Eve/VirtualCamera/EveVirtualCameraSystem_Blue.cpp
    Eve/VirtualCamera/EveVirtualCameraTransition.cpp
    Eve/VirtualCamera/EveVirtualCameraTransition.h
    Eve/VirtualCamera/EveVirtualCameraTransition_Blue.cpp
    Eve/Volume/EveBoxVolume.cpp
    Eve/Volume/EveBoxVolume.h
    Eve/Volume/EveBoxVolume_Blue.cpp
    Eve/Volume/EveEllipsoidVolume.cpp
    Eve/Volume/EveEllipsoidVolume.h
    Eve/Volume/EveEllipsoidVolume_Blue.cpp
    Eve/Volume/EveSphereVolume.cpp
    Eve/Volume/EveSphereVolume.h
    Eve/Volume/EveSphereVolume_Blue.cpp
    Eve/Volume/IEveVolume.h
    Eve/EveCamera.cpp
    Eve/EveCamera.h
    Eve/EveCamera_Blue.cpp
    Eve/EveComponentRegistry.cpp
    Eve/EveComponentRegistry.h
    Eve/EveComponentRegistry_Blue.cpp
    Eve/EveConstantBufferFormats.h
    Eve/EveDistanceField.cpp
    Eve/EveDistanceField.h
    Eve/EveDistanceField_Blue.cpp
    Eve/AudioGameObject.cpp
    Eve/AudioGameObject.h
    Eve/AudioGameObject_Blue.cpp
    Eve/EveTriggerVolume.cpp
    Eve/EveTriggerVolume.h
    Eve/EveTriggerVolume_Blue.cpp
    Eve/EveVolumeObject.cpp
    Eve/EveVolumeObject.h
    Eve/EveVolumeObject_Blue.cpp
    Eve/EveEffectRoot2.cpp
    Eve/EveEffectRoot2.h
    Eve/EveEffectRoot2_Blue.cpp
    Eve/EveEntity.cpp
    Eve/EveEntity.h
    Eve/EveEntity_Blue.cpp
    Eve/EveInstancedMeshManager.cpp
    Eve/EveInstancedMeshManager.h
    Eve/EveLensflare.cpp
    Eve/EveLensflare.h
    Eve/EveLensflare_Blue.cpp
    Eve/EveLODHelper.cpp
    Eve/EveLODHelper.h
    Eve/EveMultiEffect.cpp
    Eve/EveMultiEffect.h
    Eve/EveMultiEffect_Blue.cpp
    Eve/EveMultiEffectParameter.cpp
    Eve/EveMultiEffectParameter.h
    Eve/EveMultiEffectParameter_Blue.cpp
    Eve/EveOccluder.cpp
    Eve/EveOccluder.h
    Eve/EveOccluder_Blue.cpp
    Eve/EveParticleDirectForce.cpp
    Eve/EveParticleDirectForce.h
    Eve/EveParticleDirectForce_Blue.cpp
    Eve/EveParticleDragForce.cpp
    Eve/EveParticleDragForce.h
    Eve/EveParticleDragForce_Blue.cpp
    Eve/EveParticleSpringAttractor.cpp
    Eve/EveParticleSpringAttractor.h
    Eve/EveParticleSpringAttractor_Blue.cpp
	Eve/EvePicking.cpp
	Eve/EvePicking.h
	Eve/EvePicking_Blue.cpp
    Eve/EvePlanet.cpp
    Eve/EvePlanet.h
    Eve/EvePlanet_Blue.cpp
    Eve/EveRootTransform.cpp
    Eve/EveRootTransform.h
    Eve/EveRootTransform_Blue.cpp
    Eve/EveSceneView.cpp
    Eve/EveSceneView.h
    Eve/EveSpaceScene.cpp
    Eve/EveSpaceScene.h
    Eve/EveSpaceScene_Blue.cpp
    Eve/EveSpaceSceneRenderDriver.cpp
    Eve/EveSpaceSceneRenderDriver.h
    Eve/EveSpaceSceneRenderDriver_Blue.cpp
    Eve/EveStarfield.cpp
    Eve/EveStarfield.h
    Eve/EveStarfield_Blue.cpp
    Eve/EveTransform.cpp
    Eve/EveTransform.h
    Eve/EveTransform_Blue.cpp
    Eve/EveUpdateContext.h
    Eve/IEveAudioOccluderOwner.h
    Eve/IEveFiringEffectElement.h
    Eve/IEveShadowCaster.h
    Eve/IEveSpaceObject2.h
    Eve/IEveTransform.h
    Eve/IEveUnboundedRenderable.h
    Font/Tr2FontManager.cpp
    Font/Tr2FontManager.h
    Font/Tr2FontManager_Blue.cpp
    Font/Tr2FontMeasurer.cpp
    Font/Tr2FontMeasurer.h
    Font/Tr2FontMeasurer_Blue.cpp
    Font/Tr2SBit.cpp
    Font/Tr2SBit.h
    Font/Tr2SBit_Blue.cpp
    include/ITr2AnimationUpdater.h
    include/ITr2BoundingBox.h
    include/ITr2DebugRenderer.h
    include/ITr2GpuBuffer.h
    include/ITr2InstanceData.h
    include/ITr2Interior.h
    include/ITr2MultiPassScene.h
    include/ITr2PoseModifier.h
    include/ITr2Scene.h
    include/ITr2Updateable.h
    include/ITr2ValueBinding.h
    include/ITriColor.h
    include/ITriDevice.h
    include/ITriDuration.h
    include/ITriEffectParameter.h
    include/ITriMatrix.h
    include/ITriQuaternion.h
    include/ITriTargetable.h
    include/ITriTextureRes.h
    include/ITriVector.h
    include/Point.h
    include/Rect.h
    include/Tr2Curve.h
    include/Tr2WindowHandle.h
    include/TriColor.h
    include/TriCurveSetTime.h
    include/TriMath.h
    include/TriMath.h
    include/TriQuaternion.h
    include/TriVector.h
    Interior/Tr2InteriorConstantBufferFormats.h
    Interior/Tr2InteriorLightSet.cpp
    Interior/Tr2InteriorLightSet.h
    Interior/Tr2InteriorLightSource.cpp
    Interior/Tr2InteriorLightSource.h
    Interior/Tr2InteriorLightSource_Blue.cpp
    Interior/Tr2InteriorPlaceable.cpp
    Interior/Tr2InteriorPlaceable.h
    Interior/Tr2InteriorPlaceable_Blue.cpp
    Interior/Tr2InteriorRenderBatch.cpp
    Interior/Tr2InteriorRenderBatch.h
    Interior/Tr2InteriorScene.cpp
    Interior/Tr2InteriorScene.h
    Interior/Tr2InteriorScene_Blue.cpp
    Interior/Tr2InteriorVisualization.h
    Interior/Tr2IntSkinnedObject.cpp
    Interior/Tr2IntSkinnedObject.h
    Interior/Tr2IntSkinnedObject_Blue.cpp
    Lights/ITr2LightOwner.h
    Lights/Tr2FactionLight.cpp
    Lights/Tr2FactionLight.h
    Lights/Tr2FactionLight_Blue.cpp
    Lights/Tr2Light.cpp
    Lights/Tr2Light.h
    Lights/Tr2Light_Blue.cpp
    Lights/Tr2PointLight.cpp
    Lights/Tr2PointLight.h
    Lights/Tr2PointLight_Blue.cpp
    Lights/Tr2SpotLight.cpp
    Lights/Tr2SpotLight.h
    Lights/Tr2SpotLight_Blue.cpp
    Lights/Tr2TexturedPointLight.cpp
    Lights/Tr2TexturedPointLight.h
    Lights/Tr2TexturedPointLight_Blue.cpp
    Painter/ITr2Paintable.h
    Painter/Tr2Brush.cpp
    Painter/Tr2Brush.h
    Painter/Tr2Brush_Blue.cpp
    Painter/Tr2Painter.cpp
    Painter/Tr2Painter.h
    Painter/Tr2Painter_Blue.cpp
    Painter/Tr2PainterImpacts.cpp
    Painter/Tr2PainterImpacts.h
    Painter/Tr2PainterPool.cpp
    Painter/Tr2PainterPool.h
    Painter/Tr2PainterPool_Blue.cpp
    Raytracing/Tr2RaytracingGeometry.cpp
    Raytracing/Tr2RaytracingGeometry.h
    Raytracing/Tr2RaytracingGeometry_Blue.cpp
    Raytracing/Tr2RaytracingManager.cpp
    Raytracing/Tr2RaytracingManager.h
    Raytracing/Tr2RaytracingManager_Blue.cpp
    Raytracing/Tr2RaytracingVertexTransforms.cpp
    Raytracing/Tr2RaytracingVertexTransforms.h
    Particle/ITr2GenericEmitter.h
    Particle/ITr2GenericParticleConstraint.h
    Particle/ITr2ParticleForce.h
    Particle/Tr2CapsuleShapeAttributeGenerator.cpp
    Particle/Tr2CapsuleShapeAttributeGenerator.h
    Particle/Tr2CapsuleShapeAttributeGenerator_Blue.cpp
    Particle/Tr2ConsecutiveIntegerAttributeGenerator.cpp
    Particle/Tr2ConsecutiveIntegerAttributeGenerator.h
    Particle/Tr2ConsecutiveIntegerAttributeGenerator_Blue.cpp
    Particle/Tr2DynamicEmitter.cpp
    Particle/Tr2DynamicEmitter.h
    Particle/Tr2DynamicEmitter_Blue.cpp
    Particle/Tr2ElementBlendConstraint.cpp
    Particle/Tr2ElementBlendConstraint.h
    Particle/Tr2ElementBlendConstraint_Blue.cpp
    Particle/Tr2ForceSphereVolume.cpp
    Particle/Tr2ForceSphereVolume.h
    Particle/Tr2ForceSphereVolume_Blue.cpp
    Particle/Tr2GpuParticleSystem.cpp
    Particle/Tr2GpuParticleSystem.h
    Particle/Tr2GpuParticleSystem_Blue.cpp
    Particle/Tr2GpuSharedEmitter.cpp
    Particle/Tr2GpuSharedEmitter.h
    Particle/Tr2GpuSharedEmitter_Blue.cpp
    Particle/Tr2GpuUniqueEmitter.cpp
    Particle/Tr2GpuUniqueEmitter.h
    Particle/Tr2GpuUniqueEmitter_Blue.cpp
    Particle/Tr2ParticleAttractorForce.cpp
    Particle/Tr2ParticleAttractorForce.h
    Particle/Tr2ParticleAttractorForce_Blue.cpp
    Particle/Tr2ParticleDirectForce.cpp
    Particle/Tr2ParticleDirectForce.h
    Particle/Tr2ParticleDirectForce_Blue.cpp
    Particle/Tr2ParticleDragForce.cpp
    Particle/Tr2ParticleDragForce.h
    Particle/Tr2ParticleDragForce_Blue.cpp
    Particle/Tr2ParticleElementDeclaration.cpp
    Particle/Tr2ParticleElementDeclaration.h
    Particle/Tr2ParticleElementDeclaration_Blue.cpp
    Particle/Tr2ParticleFluidDragForce.cpp
    Particle/Tr2ParticleFluidDragForce.h
    Particle/Tr2ParticleFluidDragForce_Blue.cpp
    Particle/Tr2ParticleSpring.cpp
    Particle/Tr2ParticleSpring.h
    Particle/Tr2ParticleSpring_Blue.cpp
    Particle/Tr2ParticleSystem.cpp
    Particle/Tr2ParticleSystem.h
    Particle/Tr2ParticleSystem_Blue.cpp
    Particle/Tr2ParticleTurbulenceForce.cpp
    Particle/Tr2ParticleTurbulenceForce.h
    Particle/Tr2ParticleTurbulenceForce_Blue.cpp
    Particle/Tr2ParticleVortexForce.cpp
    Particle/Tr2ParticleVortexForce.h
    Particle/Tr2ParticleVortexForce_Blue.cpp
    Particle/Tr2PlaneConstraint.cpp
    Particle/Tr2PlaneConstraint.h
    Particle/Tr2PlaneConstraint_Blue.cpp
    Particle/Tr2RandomDirectionAttributeGenerator.cpp
    Particle/Tr2RandomDirectionAttributeGenerator.h
    Particle/Tr2RandomDirectionAttributeGenerator_Blue.cpp
    Particle/Tr2RandomIntegerAttributeGenerator.cpp
    Particle/Tr2RandomIntegerAttributeGenerator.h
    Particle/Tr2RandomIntegerAttributeGenerator_Blue.cpp
    Particle/Tr2RandomUniformAttributeGenerator.cpp
    Particle/Tr2RandomUniformAttributeGenerator.h
    Particle/Tr2RandomUniformAttributeGenerator_Blue.cpp
    Particle/Tr2SphereConstraint.cpp
    Particle/Tr2SphereConstraint.h
    Particle/Tr2SphereConstraint_Blue.cpp
    Particle/Tr2SphereShapeAttributeGenerator.cpp
    Particle/Tr2SphereShapeAttributeGenerator.h
    Particle/Tr2SphereShapeAttributeGenerator_Blue.cpp
    Particle/Tr2StaticEmitter.cpp
    Particle/Tr2StaticEmitter.h
    Particle/Tr2StaticEmitter_Blue.cpp
    PostProcess/Effects/Tr2PPBloomEffect.cpp
    PostProcess/Effects/Tr2PPBloomEffect.h
    PostProcess/Effects/Tr2PPBloomEffect_Blue.cpp
    PostProcess/Effects/Tr2PPColorCorrectionEffect.cpp
    PostProcess/Effects/Tr2PPColorCorrectionEffect.h
    PostProcess/Effects/Tr2PPColorCorrectionEffect_Blue.cpp
    PostProcess/Effects/Tr2PPDepthOfFieldEffect.cpp
    PostProcess/Effects/Tr2PPDepthOfFieldEffect.h
    PostProcess/Effects/Tr2PPDepthOfFieldEffect_Blue.cpp
    PostProcess/Effects/Tr2PPDesaturateEffect.cpp
    PostProcess/Effects/Tr2PPDesaturateEffect.h
    PostProcess/Effects/Tr2PPDesaturateEffect_Blue.cpp
    PostProcess/Effects/Tr2PPDynamicExposureEffect.cpp
    PostProcess/Effects/Tr2PPDynamicExposureEffect.h
    PostProcess/Effects/Tr2PPDynamicExposureEffect_Blue.cpp
    PostProcess/Effects/Tr2PPEffect.cpp
    PostProcess/Effects/Tr2PPEffect.h
    PostProcess/Effects/Tr2PPEffect_Blue.cpp
    PostProcess/Effects/Tr2PPFadeEffect.cpp
    PostProcess/Effects/Tr2PPFadeEffect.h
    PostProcess/Effects/Tr2PPFadeEffect_Blue.cpp
    PostProcess/Effects/Tr2PPFilmGrainEffect.cpp
    PostProcess/Effects/Tr2PPFilmGrainEffect.h
    PostProcess/Effects/Tr2PPFilmGrainEffect_Blue.cpp
    PostProcess/Effects/Tr2PPFogEffect.cpp
    PostProcess/Effects/Tr2PPFogEffect.h
    PostProcess/Effects/Tr2PPFogEffect_Blue.cpp
    PostProcess/Effects/Tr2PPGenericEffect.cpp
    PostProcess/Effects/Tr2PPGenericEffect.h
    PostProcess/Effects/Tr2PPGenericEffect_Blue.cpp
    PostProcess/Effects/Tr2PPGodRaysEffect.cpp
    PostProcess/Effects/Tr2PPGodRaysEffect.h
    PostProcess/Effects/Tr2PPGodRaysEffect_Blue.cpp
    PostProcess/Effects/Tr2PPLutEffect.cpp
    PostProcess/Effects/Tr2PPLutEffect.h
    PostProcess/Effects/Tr2PPLutEffect_Blue.cpp
    PostProcess/Effects/Tr2PPSignalLossEffect.cpp
    PostProcess/Effects/Tr2PPSignalLossEffect.h
    PostProcess/Effects/Tr2PPSignalLossEffect_Blue.cpp
    PostProcess/Effects/Tr2PPTaaEffect.cpp
    PostProcess/Effects/Tr2PPTaaEffect.h
    PostProcess/Effects/Tr2PPTaaEffect_Blue.cpp
    PostProcess/Effects/Tr2PPTonemappingEffect.cpp
    PostProcess/Effects/Tr2PPTonemappingEffect.h
    PostProcess/Effects/Tr2PPTonemappingEffect_Blue.cpp
    PostProcess/Effects/Tr2PPVignetteEffect.cpp
    PostProcess/Effects/Tr2PPVignetteEffect.h
    PostProcess/Effects/Tr2PPVignetteEffect_Blue.cpp
    PostProcess/ITr2PostProcessOwner.h
    PostProcess/Tr2PostProcess2.cpp
    PostProcess/Tr2PostProcess2.h
    PostProcess/Tr2PostProcess2_Blue.cpp
    PostProcess/Tr2PostProcessAttributes.cpp
    PostProcess/Tr2PostProcessAttributes.h
    PostProcess/Tr2PostProcessAttributes_Blue.cpp
    PostProcess/Tr2PostProcessRenderer.cpp
    PostProcess/Tr2PostProcessRenderer.h
    PostProcess/Tr2PostProcessRenderer_Blue.cpp
    PostProcess/Tr2PostProcessEnums.h
    RenderJob/ITriRenderStep.h
    RenderJob/Tr2RenderJobs.cpp
    RenderJob/Tr2RenderJobs.h
    RenderJob/Tr2RenderJobs_Blue.cpp
    RenderJob/TriRenderJob.cpp
    RenderJob/TriRenderJob.h
    RenderJob/TriRenderJob_Blue.cpp
    RenderJob/TriRenderStep.cpp
    RenderJob/TriRenderStep.h
    RenderJob/TriRenderStep_Blue.cpp
    RenderJob/TriStepClear.cpp
    RenderJob/TriStepClear.h
    RenderJob/TriStepClear_Blue.cpp
    RenderJob/TriStepClearUav.cpp
    RenderJob/TriStepClearUav.h
    RenderJob/TriStepClearUav_Blue.cpp
    RenderJob/TriStepCopyRenderTarget.cpp
    RenderJob/TriStepCopyRenderTarget.h
    RenderJob/TriStepCopyRenderTarget_Blue.cpp
    RenderJob/TriStepEnableWireframeMode.cpp
    RenderJob/TriStepEnableWireframeMode.h
    RenderJob/TriStepEnableWireframeMode_Blue.cpp
    RenderJob/Tr2StepExecuteRenderNode.cpp
    RenderJob/Tr2StepExecuteRenderNode.h
    RenderJob/Tr2StepExecuteRenderNode_Blue.cpp
    RenderJob/TriStepFilterVisibilityResults.cpp
    RenderJob/TriStepFilterVisibilityResults.h
    RenderJob/TriStepFilterVisibilityResults_Blue.cpp
    RenderJob/TriStepGenerateMipMaps.cpp
    RenderJob/TriStepGenerateMipMaps.h
    RenderJob/TriStepGenerateMipMaps_Blue.cpp
    RenderJob/TriStepPopDepthStencil.cpp
    RenderJob/TriStepPopDepthStencil.h
    RenderJob/TriStepPopDepthStencil_Blue.cpp
    RenderJob/TriStepPopProjection.cpp
    RenderJob/TriStepPopProjection.h
    RenderJob/TriStepPopProjection_Blue.cpp
    RenderJob/TriStepPopRenderTarget.cpp
    RenderJob/TriStepPopRenderTarget.h
    RenderJob/TriStepPopRenderTarget_Blue.cpp
    RenderJob/TriStepPopViewport.cpp
    RenderJob/TriStepPopViewport.h
    RenderJob/TriStepPopViewport_Blue.cpp
    RenderJob/TriStepPopViewTransform.cpp
    RenderJob/TriStepPopViewTransform.h
    RenderJob/TriStepPopViewTransform_Blue.cpp
    RenderJob/TriStepPresentSwapChain.cpp
    RenderJob/TriStepPresentSwapChain.h
    RenderJob/TriStepPresentSwapChain_Blue.cpp
    RenderJob/TriStepPushDepthStencil.cpp
    RenderJob/TriStepPushDepthStencil.h
    RenderJob/TriStepPushDepthStencil_Blue.cpp
    RenderJob/TriStepPushProjection.cpp
    RenderJob/TriStepPushProjection.h
    RenderJob/TriStepPushProjection_Blue.cpp
    RenderJob/TriStepPushRenderTarget.cpp
    RenderJob/TriStepPushRenderTarget.h
    RenderJob/TriStepPushRenderTarget_Blue.cpp
    RenderJob/TriStepPushViewport.cpp
    RenderJob/TriStepPushViewport.h
    RenderJob/TriStepPushViewport_Blue.cpp
    RenderJob/TriStepPushViewTransform.cpp
    RenderJob/TriStepPushViewTransform.h
    RenderJob/TriStepPushViewTransform_Blue.cpp
    RenderJob/TriStepPythonCB.cpp
    RenderJob/TriStepPythonCB.h
    RenderJob/TriStepPythonCB_Blue.cpp
    RenderJob/TriStepRemoteSync.cpp
    RenderJob/TriStepRemoteSync.h
    RenderJob/TriStepRemoteSync_Blue.cpp
    RenderJob/TriStepRemoteUpdate.cpp
    RenderJob/TriStepRemoteUpdate.h
    RenderJob/TriStepRemoteUpdate_Blue.cpp
    RenderJob/TriStepRenderAtlas.cpp
    RenderJob/TriStepRenderAtlas.h
    RenderJob/TriStepRenderAtlas_Blue.cpp
    RenderJob/TriStepRenderDebug.cpp
    RenderJob/TriStepRenderDebug.h
    RenderJob/TriStepRenderDebug_Blue.cpp
    RenderJob/TriStepRenderEffect.cpp
    RenderJob/TriStepRenderEffect.h
    RenderJob/TriStepRenderEffect_Blue.cpp
    RenderJob/TriStepRenderFps.cpp
    RenderJob/TriStepRenderFps.h
    RenderJob/TriStepRenderFps_Blue.cpp
    RenderJob/TriStepRenderLineGraph.cpp
    RenderJob/TriStepRenderLineGraph.h
    RenderJob/TriStepRenderLineGraph_Blue.cpp
    RenderJob/TriStepRenderObject.cpp
    RenderJob/TriStepRenderObject.h
    RenderJob/TriStepRenderObject_Blue.cpp
    RenderJob/TriStepRenderPass.cpp
    RenderJob/TriStepRenderPass.h
    RenderJob/TriStepRenderPass_Blue.cpp
    RenderJob/TriStepRenderScene.cpp
    RenderJob/TriStepRenderScene.h
    RenderJob/TriStepRenderScene_Blue.cpp
    RenderJob/TriStepRenderSceneDebug.cpp
    RenderJob/TriStepRenderSceneDebug.h
    RenderJob/TriStepRenderSceneDebug_Blue.cpp
    RenderJob/TriStepRenderTexture.cpp
    RenderJob/TriStepRenderTexture.h
    RenderJob/TriStepRenderTexture_Blue.cpp
    RenderJob/TriStepResolve.cpp
    RenderJob/TriStepResolve.h
    RenderJob/TriStepResolve_Blue.cpp
    RenderJob/TriStepRunComputeShader.cpp
    RenderJob/TriStepRunComputeShader.h
    RenderJob/TriStepRunComputeShader_Blue.cpp
    RenderJob/TriStepRunJob.cpp
    RenderJob/TriStepRunJob.h
    RenderJob/TriStepRunJob_Blue.cpp
    RenderJob/TriStepSetDebugRenderer.cpp
    RenderJob/TriStepSetDebugRenderer.h
    RenderJob/TriStepSetDebugRenderer_Blue.cpp
    RenderJob/TriStepSetDepthStencil.cpp
    RenderJob/TriStepSetDepthStencil.h
    RenderJob/TriStepSetDepthStencil_Blue.cpp
    RenderJob/TriStepSetProjection.cpp
    RenderJob/TriStepSetProjection.h
    RenderJob/TriStepSetProjection_Blue.cpp
    RenderJob/TriStepSetRenderState.cpp
    RenderJob/TriStepSetRenderState.h
    RenderJob/TriStepSetRenderState_Blue.cpp
    RenderJob/TriStepSetRenderTarget.cpp
    RenderJob/TriStepSetRenderTarget.h
    RenderJob/TriStepSetRenderTarget_Blue.cpp
    RenderJob/TriStepSetStandardRenderStates.cpp
    RenderJob/TriStepSetStandardRenderStates.h
    RenderJob/TriStepSetStandardRenderStates_Blue.cpp
    RenderJob/TriStepSetUpscalingContextID.cpp
    RenderJob/TriStepSetUpscalingContextID.h
    RenderJob/TriStepSetUpscalingContextID_Blue.cpp
    RenderJob/TriStepSetVariableStore.cpp
    RenderJob/TriStepSetVariableStore.h
    RenderJob/TriStepSetVariableStore_Blue.cpp
    RenderJob/TriStepSetView.cpp
    RenderJob/TriStepSetView.h
    RenderJob/TriStepSetView_Blue.cpp
    RenderJob/TriStepSetViewport.cpp
    RenderJob/TriStepSetViewport.h
    RenderJob/TriStepSetViewport_Blue.cpp
    RenderJob/TriStepSetVisualizationMode.cpp
    RenderJob/TriStepSetVisualizationMode.h
    RenderJob/TriStepSetVisualizationMode_Blue.cpp
    RenderJob/TriStepTestBlocking.cpp
    RenderJob/TriStepTestBlocking.h
    RenderJob/TriStepTestBlocking_Blue.cpp
    RenderJob/TriStepToggleCubemap.cpp
    RenderJob/TriStepToggleCubemap.h
    RenderJob/TriStepToggleCubemap_Blue.cpp
    RenderJob/TriStepUpdate.cpp
    RenderJob/TriStepUpdate.h
    RenderJob/TriStepUpdate_Blue.cpp
    Resources/Procedural/Base64Encoding.cpp
    Resources/Procedural/Base64Encoding.h
    Resources/Procedural/GradientTexture.cpp
    Resources/Procedural/GradientTexture.h
    Resources/Procedural/SolidColorTexture.cpp
    Resources/Procedural/SolidColorTexture.h
    Resources/TexturePipeline/ITr2TexturePipelineStep.h
    Resources/TexturePipeline/Tr2TexturePipeline.cpp
    Resources/TexturePipeline/Tr2TexturePipeline.h
    Resources/TexturePipeline/Tr2TexturePipeline_Blue.cpp
    Resources/TexturePipeline/Tr2TexturePipelineStepCompress.cpp
    Resources/TexturePipeline/Tr2TexturePipelineStepCompress.h
    Resources/TexturePipeline/Tr2TexturePipelineStepCompress_Blue.cpp
    Resources/TexturePipeline/Tr2TexturePipelineStepGenerateMips.cpp
    Resources/TexturePipeline/Tr2TexturePipelineStepGenerateMips.h
    Resources/TexturePipeline/Tr2TexturePipelineStepGenerateMips_Blue.cpp
    Resources/TexturePipeline/Tr2TexturePipelineStepLimitSize.cpp
    Resources/TexturePipeline/Tr2TexturePipelineStepLimitSize.h
    Resources/TexturePipeline/Tr2TexturePipelineStepLimitSize_Blue.cpp
    Resources/TexturePipeline/Tr2TexturePipelineStepLoad.cpp
    Resources/TexturePipeline/Tr2TexturePipelineStepLoad.h
    Resources/TexturePipeline/Tr2TexturePipelineStepLoad_Blue.cpp
    Resources/TexturePipeline/Tr2TexturePipelineStepPack.cpp
    Resources/TexturePipeline/Tr2TexturePipelineStepPack.h
    Resources/TexturePipeline/Tr2TexturePipelineStepPack_Blue.cpp
    Resources/Tr2AsyncSave.cpp
    Resources/Tr2AsyncSave.h
    Resources/Tr2CmfContent.cpp
    Resources/Tr2CmfContent.h
    Resources/Tr2EffectRes.cpp
    Resources/Tr2EffectRes.h
    Resources/Tr2EffectRes_Blue.cpp
    Resources/Tr2GeometryProvider.cpp
    Resources/Tr2GeometryProvider.h
    Resources/Tr2GeometryProvider_Blue.cpp
    Resources/Tr2GrannyStateRes.cpp
    Resources/Tr2GrannyStateRes.h
    Resources/Tr2GrannyStateRes_Blue.cpp
    Resources/Tr2ImageRes.cpp
    Resources/Tr2ImageRes.h
    Resources/Tr2ImageRes_Blue.cpp
    Resources/Tr2LightProfileRes.cpp
    Resources/Tr2LightProfileRes.h
    Resources/Tr2LightProfileRes_Blue.cpp
    Resources/Tr2LoadPrepareFence.cpp
    Resources/Tr2LoadPrepareFence.h
    Resources/Tr2LodResource.h
    Resources/Tr2MaterialRes.cpp
    Resources/Tr2MaterialRes.h
    Resources/Tr2MaterialRes_Blue.cpp
    Resources/Tr2ProceduralCube.cpp
    Resources/Tr2ProceduralCube.h
    Resources/Tr2ProceduralCube_Blue.cpp
    Resources/Tr2ProceduralGeometryProvider.cpp
    Resources/Tr2ProceduralGeometryProvider.h
    Resources/Tr2ProceduralGeometryProvider_Blue.cpp
    Resources/Tr2ProceduralSierpinski.cpp
    Resources/Tr2ProceduralSierpinski.h
    Resources/Tr2ProceduralSierpinski_Blue.cpp
    Resources/Tr2TextureLodManager.cpp
    Resources/Tr2TextureLodManager.h
    Resources/Tr2TextureLodManager_Blue.cpp
    Resources/TriGeometryRes.cpp
    Resources/TriGeometryRes.h
    Resources/TriGeometryRes_Blue.cpp
    Resources/TriGrannyRes.cpp
    Resources/TriGrannyRes.h
    Resources/TriGrannyRes_Blue.cpp
    Resources/TriTextureRes.cpp
    Resources/TriTextureRes.h
    Resources/TriTextureRes_Blue.cpp
    Shader/Parameter/Tr2FloatParameter.cpp
    Shader/Parameter/Tr2FloatParameter.h
    Shader/Parameter/Tr2FloatParameter_Blue.cpp
    Shader/Parameter/Tr2GeometryBufferParameter.cpp
    Shader/Parameter/Tr2GeometryBufferParameter.h
    Shader/Parameter/Tr2GeometryBufferParameter_Blue.cpp
    Shader/Parameter/Tr2Matrix4Parameter.cpp
    Shader/Parameter/Tr2Matrix4Parameter.h
    Shader/Parameter/Tr2Matrix4Parameter_Blue.cpp
    Shader/Parameter/Tr2RuntimeTextureParameter.cpp
    Shader/Parameter/Tr2RuntimeTextureParameter.h
    Shader/Parameter/Tr2RuntimeTextureParameter_Blue.cpp
    Shader/Parameter/Tr2TextureAnimationParameter.cpp
    Shader/Parameter/Tr2TextureAnimationParameter.h
    Shader/Parameter/Tr2TextureAnimationParameter_Blue.cpp
    Shader/Parameter/Tr2Vector2Parameter.cpp
    Shader/Parameter/Tr2Vector2Parameter.h
    Shader/Parameter/Tr2Vector2Parameter_Blue.cpp
    Shader/Parameter/Tr2Vector3Parameter.cpp
    Shader/Parameter/Tr2Vector3Parameter.h
    Shader/Parameter/Tr2Vector3Parameter_Blue.cpp
    Shader/Parameter/Tr2Vector4Parameter.cpp
    Shader/Parameter/Tr2Vector4Parameter.h
    Shader/Parameter/Tr2Vector4Parameter_Blue.cpp
    Shader/Parameter/TriTextureParameter.cpp
    Shader/Parameter/TriTextureParameter.h
    Shader/Parameter/TriTextureParameter_Blue.cpp
    Shader/Parameter/TriTransformParameter.cpp
    Shader/Parameter/TriTransformParameter.h
    Shader/Parameter/TriTransformParameter_Blue.cpp
    Shader/Parameter/TriVariableParameter.cpp
    Shader/Parameter/TriVariableParameter.h
    Shader/Parameter/TriVariableParameter_Blue.cpp
    Shader/Utils/Tr2DataTextureManager.cpp
    Shader/Utils/Tr2DataTextureManager.h
    Shader/Utils/Tr2DataTextureManager_Blue.cpp
    Shader/IShaderConfigurer.h
    Shader/Tr2Effect.cpp
    Shader/Tr2Effect.h
    Shader/Tr2Effect_Blue.cpp
    Shader/Tr2EffectDescription.cpp
    Shader/Tr2EffectDescription.h
    Shader/Tr2EffectStateManager.cpp
    Shader/Tr2EffectStateManager.h
    Shader/Tr2Material.cpp
    Shader/Tr2Material.h
    Shader/Tr2Material_Blue.cpp
    Shader/Tr2Shader.cpp
    Shader/Tr2Shader.h
    Shader/Tr2Shader_Blue.cpp
    Shader/Tr2ShaderBuffer.cpp
    Shader/Tr2ShaderBuffer.h
    Shader/Tr2ShaderBuffer_Blue.cpp
    Shader/Tr2StaticResourceBindings.cpp
    Shader/Tr2StaticResourceBindings.h
    Sprite2d/ITr2Sprite2dRenderer.h
    Sprite2d/ITr2Sprite2dTexture.h
    Sprite2d/ITr2SpriteObject.h
    Sprite2d/Tr2Sprite2d.cpp
    Sprite2d/Tr2Sprite2d.h
    Sprite2d/Tr2Sprite2d_Blue.cpp
    Sprite2d/Tr2Sprite2dArc.cpp
    Sprite2d/Tr2Sprite2dArc.h
    Sprite2d/Tr2Sprite2dArc_Blue.cpp
    Sprite2d/Tr2Sprite2dContainer.cpp
    Sprite2d/Tr2Sprite2dContainer.h
    Sprite2d/Tr2Sprite2dContainer_Blue.cpp
    Sprite2d/Tr2Sprite2dDisplayList.cpp
    Sprite2d/Tr2Sprite2dDisplayList.h
    Sprite2d/Tr2Sprite2dEffect.cpp
    Sprite2d/Tr2Sprite2dEffect.h
    Sprite2d/Tr2Sprite2dEffect_Blue.cpp
    Sprite2d/Tr2Sprite2dFrame.cpp
    Sprite2d/Tr2Sprite2dFrame.h
    Sprite2d/Tr2Sprite2dFrame_Blue.cpp
    Sprite2d/Tr2Sprite2dLayer.cpp
    Sprite2d/Tr2Sprite2dLayer.h
    Sprite2d/Tr2Sprite2dLayer_Blue.cpp
    Sprite2d/Tr2Sprite2dLine.cpp
    Sprite2d/Tr2Sprite2dLine.h
    Sprite2d/Tr2Sprite2dLine_Blue.cpp
    Sprite2d/Tr2Sprite2dLineTrace.cpp
    Sprite2d/Tr2Sprite2dLineTrace.h
    Sprite2d/Tr2Sprite2dLineTrace_Blue.cpp
    Sprite2d/Tr2Sprite2dPickingMask.cpp
    Sprite2d/Tr2Sprite2dPickingMask.h
    Sprite2d/Tr2Sprite2dPickingMask_Blue.cpp
    Sprite2d/Tr2Sprite2dPolygon.cpp
    Sprite2d/Tr2Sprite2dPolygon.h
    Sprite2d/Tr2Sprite2dPolygon_Blue.cpp
    Sprite2d/Tr2Sprite2dRenderJob.cpp
    Sprite2d/Tr2Sprite2dRenderJob.h
    Sprite2d/Tr2Sprite2dRenderJob_Blue.cpp
    Sprite2d/Tr2Sprite2dScene.cpp
    Sprite2d/Tr2Sprite2dScene.h
    Sprite2d/Tr2Sprite2dScene_Blue.cpp
    Sprite2d/Tr2Sprite2dStretch.cpp
    Sprite2d/Tr2Sprite2dStretch.h
    Sprite2d/Tr2Sprite2dStretch_Blue.cpp
    Sprite2d/Tr2Sprite2dStretchVertical.cpp
    Sprite2d/Tr2Sprite2dStretchVertical.h
    Sprite2d/Tr2Sprite2dStretchVertical_Blue.cpp
    Sprite2d/Tr2Sprite2dTextObject.cpp
    Sprite2d/Tr2Sprite2dTextObject.h
    Sprite2d/Tr2Sprite2dTextObject_Blue.cpp
    Sprite2d/Tr2Sprite2dTexture.cpp
    Sprite2d/Tr2Sprite2dTexture.h
    Sprite2d/Tr2Sprite2dTexture_Blue.cpp
    Sprite2d/Tr2Sprite2dTransform.cpp
    Sprite2d/Tr2Sprite2dTransform.h
    Sprite2d/Tr2Sprite2dTransform_Blue.cpp
    Sprite2d/Tr2SpriteObject.cpp
    Sprite2d/Tr2SpriteObject.h
    Sprite2d/Tr2SpriteObject_Blue.cpp
    UI/IUILib.h
    UI/Scancodes.cpp
    UI/Scancodes.h
    UI/Scancodes.mm
    UI/TouchBar.h
    UI/TouchBar.mm
    UI/Tr2MainWindow.cpp
    UI/Tr2MainWindow.h
    UI/Tr2MainWindow_Blue.cpp
    UI/Tr2MainWindow_MacOS.mm
    UI/Tr2MainWindow_Windows.cpp
    UI/Tr2MouseCursor.cpp
    UI/Tr2MouseCursor.h
    UI/Tr2MouseCursor_Blue.cpp
    UI/Tr2MouseCursor_MacOS.mm
    UI/Tr2PresentParameters.cpp
    UI/Tr2PresentParameters.h
    UI/Tr2PresentParameters_Blue.cpp
    UI/UIChoosers.cpp
    UI/UIChoosers.h
    UI/WindowIcon.cpp
    UI/WindowIcon.h
    Utilities/BoundingBox.cpp
    Utilities/BoundingBox.h
    Utilities/BoundingSphere.cpp
    Utilities/BoundingSphere.h
    Utilities/BVH.cpp
    Utilities/BVH.h
    Utilities/GeometryUtils.cpp
    Utilities/GeometryUtils.h
    Utilities/GrannyCurveHelpers.h
    Utilities/MatrixUtils.cpp
    Utilities/MatrixUtils.h
    Utilities/Obb.cpp
    Utilities/Obb.h
    Utilities/Range.cpp
    Utilities/Range.h
    Utilities/Range_Blue.cpp
    Utilities/StringUtils.h
    Utilities/Tr2MaterialBoundsAdjustment.cpp
    Utilities/Tr2MaterialBoundsAdjustment.h
    Utilities/Vector3d.h
    Utilities/Vector4d.h
    Voxels/Builders/BaseMeshBuilder.cpp
    Voxels/Builders/BaseMeshBuilder.h
    Voxels/Builders/DualContouringBuilder.cpp
    Voxels/Builders/DualContouringBuilder.h
    Voxels/Builders/DualGridBuilder.cpp
    Voxels/Builders/DualGridBuilder.h
    Voxels/Builders/SimpleBuilder.cpp
    Voxels/Builders/SimpleBuilder.h
    Voxels/Builders/SurfaceNetsBuilder.cpp
    Voxels/Builders/SurfaceNetsBuilder.h
    Voxels/Utilities/SignedDistanceField.cpp
    Voxels/Utilities/SignedDistanceField.h
    Voxels/Utilities/SparseGrid.cpp
    Voxels/Utilities/SparseGrid.h
    Voxels/Utilities/SurfaceCuts.cpp
    Voxels/Utilities/SurfaceCuts.h
    Voxels/Utilities/VoxelGeometryHelpers.cpp
    Voxels/Utilities/VoxelGeometryHelpers.h
    Voxels/Tr2SdfVoxelTexture.cpp
    Voxels/Tr2SdfVoxelTexture.h
    Voxels/Tr2SdfVoxelTexture_Blue.cpp
    Voxels/Tr2VoxelData.cpp
    Voxels/Tr2VoxelData.h
    Voxels/Tr2VoxelData_Blue.cpp
    Voxels/Tr2VoxelGeometry.cpp
    Voxels/Tr2VoxelGeometry.h
    Voxels/Tr2VoxelGeometry_Blue.cpp
    Voxels/Tr2VoxelTexture.cpp
    Voxels/Tr2VoxelTexture.h
    Voxels/Tr2VoxelTexture_Blue.cpp
    Wod/WodBakingScene.cpp
    Wod/WodBakingScene.h
    Wod/WodBakingScene_Blue.cpp
    Wod/WodPlaceableRes.cpp
    Wod/WodPlaceableRes.h
    Wod/WodPlaceableRes_Blue.cpp
    ALResultBlue.cpp
    ALResultBlue.h
    autoversion.h
    ContinueOnMainThread.cpp
    ContinueOnMainThread.h
    EnumFilter.h
    EveSprite2dBracket.cpp
    EveSprite2dBracket.h
    EveSprite2dBracket_Blue.cpp
    EveSprite2dBracketRenderer.cpp
    EveSprite2dBracketRenderer.h
    EveSprite2dBracketRenderer_Blue.cpp
    GrannyBoneOffset.cpp
    GrannyBoneOffset.h
    GrannyBoneOffset_Blue.cpp
    IRenderCallback.h
    ITr2AttributeGenerator.h
    ITr2CurveSetOwner.h
    ITr2DynamicBindingOwner.h
    ITr2EffectValue.h
    ITr2MeshMorph.h
    ITr2PickableScene.cpp
    ITr2PickableScene.h
    ITr2Renderable.h
    ITr2RenderNode.h
    ITr2SkinnedObject.h
    ITr2SoundEmitterOwner.h
    ITr2TextureProvider.h
    ITr2VisualizationModeRenderer.h
    ITr2VolumetricRenderable.h
    ITr2WorldTransformUpdater.h
    ITriReroutable.h
    IWorldPosition.h
    PyVerCompat.h
    PriorityBlend.cpp
    PriorityBlend.h
    resource.h
    StdAfx.cpp
    StdAfx.h
    TbbStub.h
    Tr2AddSafeGrowableBuffer.h
    Tr2AtlasTexture.cpp
    Tr2AtlasTexture.h
    Tr2AtlasTexture_Blue.cpp
    Tr2BackgroundWorker.cpp
    Tr2BackgroundWorker.h
    Tr2BindingVector3.h
    Tr2BindingVector3_Blue.cpp
    Tr2Blitter.cpp
    Tr2Blitter.h
    Tr2BoundingLineSet.cpp
    Tr2BoundingLineSet.h
    Tr2BoundingLineSet_Blue.cpp
    Tr2ConstantBufferFormats.cpp
    Tr2ConstantBufferFormats.h
    Tr2CurveLineSet.cpp
    Tr2CurveLineSet.h
    Tr2CurveLineSet_Blue.cpp
    Tr2DebugRenderer.cpp
    Tr2DebugRenderer.h
    Tr2DebugRenderer_Blue.cpp
    Tr2Denoiser.cpp
    Tr2Denoiser.h
    Tr2Denoiser_Blue.cpp
    Tr2DepthStencil.cpp
    Tr2DepthStencil.h
    Tr2DepthStencil_Blue.cpp
    Tr2DeviceResource.cpp
    Tr2DeviceResource.h
    Tr2DirectInstanceData.cpp
    Tr2DirectInstanceData.h
    Tr2DirectInstanceData_Blue.cpp
    Tr2DxtCompressor.cpp
    Tr2DxtCompressor.h
    Tr2DxtCompressor_Blue.cpp
    Tr2DynamicBinding.cpp
    Tr2DynamicBinding.h
    Tr2DynamicBinding_Blue.cpp
    Tr2DynamicRingBuffer.cpp
    Tr2DynamicRingBuffer.h
    Tr2ExpressionTermInfo.cpp
    Tr2ExpressionTermInfo.h
    Tr2ExpressionTermInfo_Blue.cpp
    Tr2ExternalParameter.cpp
    Tr2ExternalParameter.h
    Tr2ExternalParameter_Blue.cpp
    Tr2Event.h
    Tr2FidelityFXDenoiser.cpp
    Tr2FidelityFXDenoiser.h
    Tr2FidelityFXDenoiser_Blue.cpp
    Tr2GpuBuffer.cpp
    Tr2GpuBuffer.h
    Tr2GpuBuffer_Blue.cpp
    Tr2GpuLight.h
    Tr2GpuProfiler.cpp
    Tr2GpuProfiler.h
    Tr2GpuProfiler_Blue.cpp
    Tr2GpuResourcePool.cpp
    Tr2GpuResourcePool.h
    Tr2GpuStructuredBuffer.cpp
    Tr2GpuStructuredBuffer.h
    Tr2GpuStructuredBuffer_Blue.cpp
    Tr2GrannyAnimation.cpp
    Tr2GrannyAnimation.h
    Tr2GrannyAnimation_Blue.cpp
    Tr2GrannyAnimationLayer.cpp
    Tr2GrannyAnimationLayer.h
    Tr2GrannyPrimitiveSet.cpp
    Tr2GrannyPrimitiveSet.h
    Tr2GrannyPrimitiveSet_Blue.cpp
    Tr2GStateAnimation.cpp
    Tr2GStateAnimation.h
    Tr2GStateAnimation_Blue.cpp
    Tr2GStateParameter.cpp
    Tr2GStateParameter.h
    Tr2GStateParameter_Blue.cpp
    Tr2HostBitmap.cpp
    Tr2HostBitmap.h
    Tr2HostBitmap_Blue.cpp
    Tr2ImageIOHelpers.cpp
    Tr2ImageIOHelpers.h
    Tr2ImpostorManager.cpp
    Tr2ImpostorManager.h
    Tr2ImpostorManager_Blue.cpp
    Tr2IndirectDrawBuffer.cpp
    Tr2IndirectDrawBuffer.h
    Tr2InstancedMesh.cpp
    Tr2InstancedMesh.h
    Tr2InstancedMesh_Blue.cpp
    Tr2KelvinColor.cpp
    Tr2KelvinColor.h
    Tr2KelvinColor_Blue.cpp
    Tr2LabelTextParser.cpp
    Tr2LightManager.cpp
    Tr2LightManager.h
    Tr2LineGraph.cpp
    Tr2LineGraph.h
    Tr2LineGraph_Blue.cpp
    Tr2LineSet.cpp
    Tr2LineSet.h
    Tr2LineSet_Blue.cpp
    Tr2ManipulationTool.cpp
    Tr2ManipulationTool.h
    Tr2ManipulationTool_Blue.cpp
    Tr2MaterialParameterStore.cpp
    Tr2MaterialParameterStore.h
    Tr2MaterialParameterStore_Blue.cpp
    Tr2Mesh.cpp
    Tr2Mesh.h
    Tr2Mesh_Blue.cpp
    Tr2MeshArea.cpp
    Tr2MeshArea.h
    Tr2MeshArea_Blue.cpp
    Tr2MeshBase.cpp
    Tr2MeshBase.h
    Tr2MeshBase_Blue.cpp
    Tr2MeshProcedural.cpp
    Tr2MeshProcedural.h
    Tr2MeshProcedural_Blue.cpp
    Tr2Model.cpp
    Tr2Model.h
    Tr2Model_Blue.cpp
    Tr2PerObjectData.cpp
    Tr2PerObjectData.h
    Tr2PersistentPerObjectData.h
    Tr2PickBuffer.cpp
    Tr2PickBuffer.h
    Tr2PlatformInfo.cpp
    Tr2PlatformInfo.h
    Tr2PlatformInfo_Blue.cpp
    Tr2PostProcess.cpp
    Tr2PostProcess.h
    Tr2PostProcess_Blue.cpp
    Tr2PrimitiveScene.cpp
    Tr2PrimitiveScene.h
    Tr2PrimitiveScene_Blue.cpp
    Tr2PrimitiveSet.cpp
    Tr2PrimitiveSet.h
    Tr2PrimitiveSet_Blue.cpp
    Tr2PrimitiveText.cpp
    Tr2PrimitiveText.h
    Tr2PrimitiveText_Blue.cpp
    Tr2ProceduralResources.cpp
    Tr2ProceduralResources.h
    Tr2ProfileTimer.cpp
    Tr2ProfileTimer.h
    Tr2ProjectBoundingBoxBracket.cpp
    Tr2ProjectBoundingBoxBracket.h
    Tr2ProjectBoundingBoxBracket_Blue.cpp
    Tr2PushPopDS.cpp
    Tr2PushPopDS.h
    Tr2PushPopRT.cpp
    Tr2PushPopRT.h
    Tr2PyValueBinding.cpp
    Tr2PyValueBinding.h
    Tr2PyValueBinding_Blue.cpp
    Tr2QuadRenderer.cpp
    Tr2QuadRenderer.h
    Tr2QuadRenderer_Blue.cpp
    Tr2ReflectionProbe.cpp
    Tr2ReflectionProbe.h
    Tr2ReflectionProbe_Blue.cpp
    Tr2RenderContext.cpp
    Tr2RenderContext.h
    Tr2RenderContext_Blue.cpp
    Tr2Renderer.cpp
    Tr2Renderer.h
    Tr2Renderer_Blue.cpp
    Tr2RenderNodeEffect.cpp
    Tr2RenderNodeEffect.h
    Tr2RenderNodeEffect_Blue.cpp
    Tr2RenderNodeSprite2dScene.cpp
    Tr2RenderNodeSprite2dScene.h
    Tr2RenderNodeSprite2dScene_Blue.cpp
    Tr2RenderTarget.cpp
    Tr2RenderTarget.h
    Tr2RenderTarget_Blue.cpp
    Tr2RenderUtils.cpp
    Tr2RenderUtils.h
    Tr2RingBuffer.cpp
    Tr2RingBuffer.h
    Tr2RingBuffer_Blue.cpp
    Tr2RingBufferImpl.h
    Tr2RotationTool.cpp
    Tr2RotationTool.h
    Tr2RotationTool_Blue.cpp
    Tr2RuntimeGpuBuffer.cpp
    Tr2RuntimeGpuBuffer.h
    Tr2RuntimeGpuBuffer_Blue.cpp
    Tr2RuntimeInstanceData.cpp
    Tr2RuntimeInstanceData.h
    Tr2RuntimeInstanceData_Blue.cpp
    Tr2ScalingTool.cpp
    Tr2ScalingTool.h
    Tr2ScalingTool_Blue.cpp
    Tr2ShadowMap.cpp
    Tr2ShadowMap.h
    Tr2ShadowMap_Blue.cpp
    Tr2ShLightingManager.cpp
    Tr2ShLightingManager.h
    Tr2ShLightingManager_Blue.cpp
    Tr2SkinnedModel.cpp
    Tr2SkinnedModel.h
    Tr2SkinnedModel_Blue.cpp
    Tr2SkinnedObject.cpp
    Tr2SkinnedObject.h
    Tr2SkinnedObject_Blue.cpp
    Tr2SkinnedObjectLOD.cpp
    Tr2SkinnedObjectLOD.h
    Tr2SolidSet.cpp
    Tr2SolidSet.h
    Tr2SolidSet_Blue.cpp
    Tr2SSAO.cpp
    Tr2SSAO.h
    Tr2SSAO_Blue.cpp
    Tr2SSSSS.cpp
    Tr2SSSSS.h
    Tr2SSSSS_Blue.cpp
    Tr2StreamingBitmapSaver.cpp
    Tr2StreamingBitmapSaver.h
    Tr2StreamingBitmapSaver_Blue.cpp
    Tr2SuballocatedBuffer.cpp
    Tr2SuballocatedBuffer.h
    Tr2SwapChain.cpp
    Tr2SwapChain.h
    Tr2SwapChain_Blue.cpp
    Tr2SyncToGpu.cpp
    Tr2SyncToGpu.h
    Tr2TextureAnimation.cpp
    Tr2TextureAnimation.h
    Tr2TextureAnimation_Blue.cpp
    Tr2TextureArray.cpp
    Tr2TextureArray.h
    Tr2TextureArray_Blue.cpp
    Tr2TextureAtlas.cpp
    Tr2TextureAtlas.h
    Tr2TextureAtlas_Blue.cpp
    Tr2TextureAtlasMan.cpp
    Tr2TextureAtlasMan.h
    Tr2TextureAtlasMan_Blue.cpp
    Tr2TextureReference.cpp
    Tr2TextureReference.h
    Tr2TextureReference_Blue.cpp
    Tr2Transform.cpp
    Tr2Transform.h
    Tr2Transform_Blue.cpp
    Tr2TranslationTool.cpp
    Tr2TranslationTool.h
    Tr2TranslationTool_Blue.cpp
    Tr2Variable.h
    Tr2VariableStore.cpp
    Tr2VariableStore.h
    Tr2VariableStore_Blue.cpp
    Tr2VectorFunctionModifier.cpp
    Tr2VectorFunctionModifier.h
    Tr2VectorFunctionModifier_Blue.cpp
    Tr2VertexDefinitionUtilities.cpp
    Tr2VertexDefinitionUtilities.h
    Tr2VideoAdapters.cpp
    Tr2VideoAdapters.h
    Tr2VideoAdapters_Blue.cpp
    Tr2VirtualAllocator.cpp
    Tr2VirtualAllocator.h
    Tr2VisibilityResults.cpp
    Tr2VisibilityResults.h
    Tr2VisibilityResults_Blue.cpp
    Tr2VolumetricsRenderer.cpp
    Tr2VolumetricsRenderer.h
    Tr2VolumetricsRenderer_Blue.cpp
    TriColor.cpp
    TriColor_Blue.cpp
    TriConstants.cpp
    TriConstants.h
    TriDebugResourceHelper.cpp
    TriDebugResourceHelper.h
    TriDebugTextRenderer.cpp
    TriDebugTextRenderer.h
    TriDebugTextRendererBitmaps.h
    TriDevice.cpp
    TriDevice.h
    TriDevice11.cpp
    TriDevice12.cpp
    TriDevice_Blue.cpp
    TriDeviceMetal.cpp
    TriDeviceStub.cpp
    TriFloat.cpp
    TriFloat.h
    TriFloat_Blue.cpp
    TriFrustum.cpp
    TriFrustum.h
    TriFrustumOrtho.cpp
    TriFrustumOrtho.h
    TriLineSet.cpp
    TriLineSet.h
    TriLineSet_Blue.cpp
    TriMath.cpp
    TriMatrix.cpp
    TriMatrix_Blue.cpp
    trinity.cpp
    TriObserverLocal.cpp
    TriObserverLocal.h
    TriObserverLocal_Blue.cpp
    TriPoolAllocator.cpp
    TriPoolAllocator.h
    TriProjection.cpp
    TriProjection.h
    TriProjection_Blue.cpp
    TriPythonContext.cpp
    TriPythonContext.h
    TriPythonThunkers.cpp
    TriPythonThunkers.h
    TriQuaternion.cpp
    TriQuaternion_Blue.cpp
    TriRect.cpp
    TriRect.h
    TriRect_Blue.cpp
    TriRenderBatch.cpp
    TriRenderBatch.h
    TriRigidOrientation.cpp
    TriRigidOrientation.h
    TriRigidOrientation_Blue.cpp
    TriSequencer.cpp
    TriSequencer.h
    TriSequencer_Blue.cpp
    TriSettings.h
    TriSettings_Blue.cpp
    TriSettingsRegistrar.h
    TriUtil.h
    TriValueBinding.cpp
    TriValueBinding.h
    TriValueBinding_Blue.cpp
    TriVariable.cpp
    TriVariable.h
    TriVector.cpp
    TriVector_Blue.cpp
    TriView.cpp
    TriView.h
    TriView_Blue.cpp
    TriViewport.h
    TriViewport_Blue.cpp
    version.h
)

if(BUILD_FOR_PYTHON_2)
    # This is only needed for py2 as the file now belongs in blue.
    # Unfortunatly the blue py2 branch cannot be updated at present due to security vulnerability work.
    # The file version in the older blue versions had diverged from this one is incompatible.
    list(APPEND _SOURCES include/ITr2DebugRenderer2.h)
endif()

set(GRANNY_RELATED_SOURCES
    Curves/Tr2GrannyEventTrack.cpp
    Curves/Tr2GrannyEventTrack.h
    Curves/Tr2GrannyEventTrack_Blue.cpp
    Curves/Tr2GrannyTrack.cpp
    Curves/Tr2GrannyTrack.h
    Curves/Tr2GrannyTrack_Blue.cpp
    Curves/Tr2GrannyTransformTrack.cpp
    Curves/Tr2GrannyTransformTrack.h
    Curves/Tr2GrannyTransformTrack_Blue.cpp
    Curves/Tr2GrannyVectorTrack.cpp
    Curves/Tr2GrannyVectorTrack.h
    Curves/Tr2GrannyVectorTrack_Blue.cpp
)

if(WITH_GRANNY)
    list(APPEND _SOURCES ${GRANNY_RELATED_SOURCES})
endif()


# Ensure that we have a sane file grouping for XCode and VS project files
if(CMAKE_GENERATOR STREQUAL "Xcode" OR CMAKE_GENERATOR MATCHES "Visual Studio.*")
    source_group(
        TREE "${CMAKE_CURRENT_SOURCE_DIR}"
        PREFIX "Sources"
        FILES ${_SOURCES}
    )
endif()

if(BUILD_FOR_PYTHON_2)
    find_package(Freetype REQUIRED NO_CMAKE_PATH)
    if(WITH_GRANNY)
        find_package(Granny REQUIRED NO_CMAKE_PATH)
    endif()
    find_package(PDM REQUIRED NO_CMAKE_PATH)
    add_library(platform_pdm_proto_wrapper ALIAS PDM::PDM)
    find_package(Blue REQUIRED NO_CMAKE_PATH)
    find_package(CcpMath REQUIRED NO_CMAKE_PATH)
    find_package(ImageIO REQUIRED NO_CMAKE_PATH)
    add_library(CcpImageIO ALIAS ImageIO)
    find_package(CcpParser REQUIRED NO_CMAKE_PATH)
    find_package(CarbonMesh CONFIG REQUIRED)
else()
    find_package(Freetype REQUIRED)
    if(WITH_GRANNY)
        find_package(granny CONFIG REQUIRED)
    endif()
    find_package(carbon-pdmprotowrapper CONFIG REQUIRED)
    find_package(carbon-blue CONFIG REQUIRED)
    find_package(carbon-math CONFIG REQUIRED)
    find_package(carbon-imageio CONFIG REQUIRED)
    find_package(carbon-parser CONFIG REQUIRED)
    find_package(PNG CONFIG REQUIRED)
    find_package(CarbonMesh CONFIG REQUIRED)
endif()

# utility function that sets properties shared between all trinity targets
function(set_shared_trinity_properties target)

    target_link_libraries(${target}
        PUBLIC
            CcpTrinityAudioAPI
        PRIVATE
            CcpImageIO
            Blue
            Freetype::Freetype
            unofficial::libsquish::squish
            AMD::FidelityFX::CACAO
            AMD::FidelityFX::CAS
            TBB::tbb
            CcpMath
            platform_pdm_proto_wrapper
            CcpParser
			GPUOpen::VulkanMemoryAllocator
            CarbonMesh
    )

    target_sources(${target} PRIVATE ${_SOURCES})
    if(WITH_GRANNY)
        target_link_libraries(${target} PRIVATE RadGameTools::Granny)
        target_compile_definitions(${target} PRIVATE WITH_GRANNY)
    endif()

    target_precompile_headers(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/StdAfx.h)
    set(destiny_target_name destiny)
    if (BUILD_FOR_PYTHON_2)
        set(destiny_target_name Destiny)
    endif ()
    get_target_property(DESTINY_INCLUDE_DIRS ${destiny_target_name} INTERFACE_INCLUDE_DIRECTORIES)
    target_include_directories(${target}
        PUBLIC
            $<TARGET_PROPERTY:PNG::PNG,INTERFACE_INCLUDE_DIRECTORIES>
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
            $<INSTALL_INTERFACE:include>
            $<TARGET_PROPERTY:PNG::PNG,INTERFACE_INCLUDE_DIRECTORIES>
            $<BUILD_INTERFACE:${DESTINY_INCLUDE_DIRS}>
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}
            ${CMAKE_CURRENT_SOURCE_DIR}/..
    )

    target_compile_definitions(${target}
        PRIVATE
            BLUE_OVERRIDE_VECTOR_TYPES=1
            TRINITYBUILD
            TRINITY_AL_WITH_BLUE_EXPOSURE=1
            TBB_ENABLED=1
            DEPRECATED_ENABLED=1
    )

    if(BUILD_FOR_PYTHON_2)
        target_compile_definitions(${target}
        PRIVATE
            BLUE_USE_LOCAL_ITr2DebugRenderer2=1
            PYTHON2_SUPPORT=1
    )
    endif()

    # override the output directory to ensure that all TrinityAL outputs end up in the same folder.
    # this is OK because we're differentiating them by OUTPUT_NAME
    set(output_directory "${CCP_PLATFORM}/${CCP_ARCHITECTURE}/${CCP_TOOLSET}/$<$<CONFIG:DEBUG>:>")
    message(STATUS "Overriding ${target} output directory to ${output_directory}")
    set_target_properties(${target}
        PROPERTIES
            FOLDER Trinity
            CXX_VISIBILITY_PRESET hidden
            ARCHIVE_OUTPUT_DIRECTORY "${output_directory}"
            LIBRARY_OUTPUT_DIRECTORY "${output_directory}"
            RUNTIME_OUTPUT_DIRECTORY "${output_directory}"
            PDB_OUTPUT_DIRECTORY ${output_directory}
            OUTPUT_NAME "_${target}"
    )

    add_trinity_dev_debug_flags(${target})

    if (INSTALL_TO_MONOLITH)

        # Install rule to ensure that our runtime and linker files are in the expected, platform-specific folders
        install(
            TARGETS ${target}
            EXPORT ${target}Targets
            CONFIGURATIONS ${CMAKE_CONFIGURATION_TYPES}
            LIBRARY DESTINATION lib/${CCP_PLATFORM}/${CCP_ARCHITECTURE}/${CCP_TOOLSET}/
            ARCHIVE DESTINATION lib/${CCP_PLATFORM}/${CCP_ARCHITECTURE}/${CCP_TOOLSET}/
            RUNTIME DESTINATION bin/${CCP_PLATFORM}/${CCP_ARCHITECTURE}/${CCP_TOOLSET}/
        )
        # Install rule for available public headers
        install(FILES ${PUBLIC_HEADER_FILES} DESTINATION include)

        configure_ccp_vendor_config_file(
            TARGET ${target}
            DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/${target}Config.cmake"
            DEPENDENCIES ""
        )

        install(FILES ${CMAKE_CURRENT_BINARY_DIR}/${target}Config.cmake DESTINATION .)
    else () # VCPKG install mode

        # Install rule to ensure that our runtime and linker files are in the vcpkg structure
        install(
                TARGETS ${target}
                EXPORT CcpTrinityTargets
                CONFIGURATIONS ${CMAKE_CONFIGURATION_TYPES}
                LIBRARY DESTINATION lib
                RUNTIME DESTINATION bin
        )

    endif ()

    ccp_enable_vs_analizers(${target})

    if(${MSVC})
        target_compile_options(${target} PRIVATE "/bigobj") # The object file generated for EveSOFData.cpp has more than 2^16 sections.
        target_compile_options(${target} PRIVATE /w14062)   # Warns about missing enum case.
    else()
        target_compile_options(${target} PRIVATE -Wswitch)  # Warns about missing enum case.
    endif()

endfunction()

option(INSTALL_TO_MONOLITH "Install this package to a perforce branch vendor folder - provided for backwards compatability" OFF)

#[[
FIXME currently the _stub platform does not build on macOS due to "unknown type name: 'CGKeyCode'"
There are probably more issues because we haven't build the stub project on macOS so far IIRC
]]
if(WIN32)
    set(TRINITY_STUB_TARGET_NAME trinity_stub)

    ccp_add_library(${TRINITY_STUB_TARGET_NAME} SHARED)
    target_compile_definitions(${TRINITY_STUB_TARGET_NAME}
    PRIVATE
        TRINITY_PLATFORM=TRINITY_STUB
        TRINITYNAME=_trinity_stub
    )

    target_link_libraries(${TRINITY_STUB_TARGET_NAME} PRIVATE TrinityAL_stub)
    set_shared_trinity_properties(${TRINITY_STUB_TARGET_NAME})
endif()

if(WIN32)
    if (BUILD_DX11)

        set(TRINITY_DX11_TARGET_NAME trinity_dx11)

        ccp_add_library(${TRINITY_DX11_TARGET_NAME} SHARED)
        target_compile_definitions(${TRINITY_DX11_TARGET_NAME}
            PRIVATE
                TRINITY_PLATFORM=TRINITY_DIRECTX11
                TRINITYNAME=_trinity_dx11
        )
        target_link_libraries(${TRINITY_DX11_TARGET_NAME} PRIVATE TrinityAL_dx11)
        set_shared_trinity_properties(${TRINITY_DX11_TARGET_NAME})
    endif()

    if (BUILD_DX12)

        set(TRINITY_DX12_TARGET_NAME trinity_dx12)

        ccp_add_library(${TRINITY_DX12_TARGET_NAME} SHARED)
        target_compile_definitions(${TRINITY_DX12_TARGET_NAME}
            PRIVATE
                TRINITY_PLATFORM=TRINITY_DIRECTX12
                TRINITYNAME=_trinity_dx12
        )
        target_link_libraries(${TRINITY_DX12_TARGET_NAME} PRIVATE TrinityAL_dx12 )
        set_shared_trinity_properties(${TRINITY_DX12_TARGET_NAME})
    endif()

elseif(APPLE)
    if(BUILD_METAL)
        enable_language(OBJCXX)

        set(TRINITY_METAL_TARGET_NAME trinity_metal)

        ccp_add_library(${TRINITY_METAL_TARGET_NAME} SHARED)
        target_compile_definitions(${TRINITY_METAL_TARGET_NAME}
            PRIVATE
                TRINITY_PLATFORM=TRINITY_METAL
                TRINITYNAME=_trinity_metal
        )
        set_shared_trinity_properties(${TRINITY_METAL_TARGET_NAME})
        target_link_libraries(${TRINITY_METAL_TARGET_NAME}
            PRIVATE
                TrinityAL_metal
                "-framework CoreFoundation"
                "-framework Cocoa"
                "-framework Carbon"
                "-framework GameController"
                "-framework Metal"
                "-framework MetalFX"
                "-framework IOKit"
                "-framework QuartzCore"
        )

        if(WITH_GRANNY)
            # Granny and gstate are built with 4-byte struct packing, which leaves pointers in their static
            # type tables unaligned on arm64. Chained fixups can't represent unaligned pointers and the linker
            # fails with "pointer not aligned", so fall back to classic rebase/bind opcodes.
            target_link_options(${TRINITY_METAL_TARGET_NAME} PRIVATE "LINKER:-no_fixup_chains")
        endif()
        
        #[[
            FIXME because we're mixing objective-c++ and c++ headers in our precompiled headers then we need to force
            one specific language for macOS. This can be fixed once we revisit our usage of precompiled headers, which is
            still very MSVC specific.
        ]]
        set(_CPP_SOURCES ${_SOURCES})
        list(FILTER _CPP_SOURCES INCLUDE REGEX "\.cpp")
        set_source_files_properties(${_CPP_SOURCES} PROPERTIES LANGUAGE OBJCXX)
        set_source_files_properties(UI/Scancodes.mm PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

        target_compile_options(${TRINITY_METAL_TARGET_NAME}
            PRIVATE
                "-fobjc-arc"
                "-fdeclspec"
                # disabling these warnings is temporary so that we don't drown in them
                "-Wno-nonportable-include-path"
                "-Wno-inconsistent-missing-override"
        )

        set_target_properties(${TRINITY_METAL_TARGET_NAME}
            PROPERTIES
                LINKER_LANGUAGE OBJCXX
                PREFIX ""
                SUFFIX ".so"
                BUILD_WITH_INSTALL_RPATH TRUE
                INSTALL_RPATH "@executable_path/."
        )
    endif()
else()
    message(FATAL_ERROR "Unsupported trinity platform, only stub would be available!")
endif()


# Targets are now handled via vcpkg features.
if (NOT INSTALL_TO_MONOLITH)
    # # Install rule for available public headers
    install(FILES ${PUBLIC_HEADER_FILES} DESTINATION include)

    install(
        EXPORT CcpTrinityTargets
        DESTINATION ${CMAKE_INSTALL_PREFIX}/share/carbon-trinity
        FILE carbon-trinityTargets.cmake
    )

    include(CMakePackageConfigHelpers)

    configure_package_config_file(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/carbon-trinityConfig.cmake.in
                                    ${CMAKE_CURRENT_BINARY_DIR}/carbon-trinityConfig.cmake
                                    INSTALL_DESTINATION share/carbon-trinity)

    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/carbon-trinityConfig.cmake
            DESTINATION share/carbon-trinity)
endif()


if(BUILD_TESTING)
    find_package(GTest CONFIG REQUIRED)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    include(GoogleTest)

    # Find exefile tool, which is used to run the tests
    if (DEFINED CMAKE_BUILD_TYPE AND NOT CMAKE_BUILD_TYPE MATCHES "Release")
        string(TOLOWER "${CMAKE_BUILD_TYPE}" CMAKE_BUILD_TYP_LOWER)
        set(EXEFILE_TOOL_NAME exefile_${CMAKE_BUILD_TYP_LOWER})
        set(SCHEDULER_NAME _scheduler_${CMAKE_BUILD_TYP_LOWER})
    else()
        set(EXEFILE_TOOL_NAME exefile)
        set(SCHEDULER_NAME _scheduler)
    endif()
    # Tests must run the exefile installed in vcpkg_installed: on macOS its rpath (@loader_path/../../lib)
    # finds CcpCore and the other runtime libraries relative to that folder.
    find_program(exefile_tool ${EXEFILE_TOOL_NAME}
        PATHS "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/tools/carbon-exefile"
        NO_DEFAULT_PATH
        NO_CACHE
        REQUIRED)
    file(REAL_PATH "${exefile_tool}" exefile_tool_real_path)
    message(STATUS "Tests run exefile: ${exefile_tool} (resolves to ${exefile_tool_real_path})")

    # Get a list of Python test sources. These are only used to trigger a rebuild of the test target when they change
    # and have nothing to do with test discovery or execution.
    file(GLOB_RECURSE PYTHON_TEST_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/tests/Python/*.py")
    # The TouchedPyFiles.h file is included in the test main cpp file and is used to trigger a rebuild of the test target
    # when any of the Python test sources change, which in turn triggers test discovery.
    add_custom_command(
        OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/TouchedPyFiles.h
        COMMAND ${CMAKE_COMMAND} -E touch ${CMAKE_CURRENT_BINARY_DIR}/TouchedPyFiles.h
        DEPENDS ${PYTHON_TEST_SOURCES}
    )

    function(set_up_trinity_tests trinity_target platform)

        set(TEST_TARGET TrinityPythonTest_${platform})

        # Set up a fake google test target that will run the python tests.
        add_executable(${TEST_TARGET} ${CMAKE_CURRENT_SOURCE_DIR}/tests/Python/GTestAdapter/GTestAdapter.cpp ${CMAKE_CURRENT_BINARY_DIR}/TouchedPyFiles.h)
        target_sources(${TEST_TARGET} PRIVATE ${PYTHON_TEST_SOURCES})
        source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}/tests/Python" FILES ${PYTHON_TEST_SOURCES})

        if (WIN32)
            add_custom_command(TARGET ${TEST_TARGET} POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:${TEST_TARGET}>
            )
            add_custom_command(TARGET ${TEST_TARGET} POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${exefile_tool} $<TARGET_FILE_DIR:${TEST_TARGET}>
            )
            set(exefile_tool $<TARGET_FILE_DIR:${TEST_TARGET}>/${EXEFILE_TOOL_NAME}.exe)
            add_custom_command(
                    TARGET ${TEST_TARGET} POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:${TEST_TARGET}> $<TARGET_FILE_DIR:${TEST_TARGET}>
                    COMMAND_EXPAND_LISTS
            )
            add_custom_command(
                    TARGET ${TEST_TARGET} POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:${trinity_target}> $<TARGET_FILE_DIR:${TEST_TARGET}>
                    COMMAND_EXPAND_LISTS
            )
        endif()

        target_compile_definitions(${TEST_TARGET} PRIVATE "EXECUTABLE_PATH=\"${exefile_tool}\"")
        target_compile_definitions(${TEST_TARGET} PRIVATE "TEST_PATH=\"${CMAKE_CURRENT_SOURCE_DIR}/tests/Python/GTestAdapter/gtest_reporter.py\"")
        target_compile_definitions(${TEST_TARGET} PRIVATE "BUILDFLAVOR=\"$<LOWER_CASE:${CMAKE_BUILD_TYPE}>\"")
        target_compile_definitions(${TEST_TARGET} PRIVATE "TRINITYFLAVOR=\"$<LOWER_CASE:$<CONFIG>>\"")
        target_compile_definitions(${TEST_TARGET} PRIVATE "TRINITYPLATFORM=\"${platform}\"")
        target_include_directories(${TEST_TARGET} PRIVATE ${CMAKE_CURRENT_BINARY_DIR})        
        target_link_libraries(${TEST_TARGET} PRIVATE GTest::gtest)
        add_dependencies(${TEST_TARGET} ${trinity_target})
        if(WIN32)
            target_compile_definitions(${TEST_TARGET} PRIVATE "PYTHON_LIB_PATH=\"$<TARGET_FILE_DIR:${TEST_TARGET}>\;$<TARGET_FILE_DIR:${trinity_target}>\;${CMAKE_CURRENT_SOURCE_DIR}/python\;${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin\;${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/lib\;${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin/python\;${Python3_STDLIB}\"")
        elseif (APPLE)
            target_compile_definitions(${TEST_TARGET} PRIVATE "PYTHON_LIB_PATH=\"${CMAKE_CURRENT_SOURCE_DIR}/tests/python:$<TARGET_FILE_DIR:${TEST_TARGET}>:$<TARGET_FILE_DIR:${trinity_target}>:${CMAKE_CURRENT_SOURCE_DIR}/python:${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin:${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/lib:${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/lib/python3.12/lib-dynload:${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin/python:${Python3_STDLIB}\"")
        else()
            message(FATAL_ERROR "Unsupported platform")
        endif ()
        # Each test executable gets its own output directory: the POST_BUILD steps above copy the same DLLs
        # (gtest, vcpkg dependencies) and exefile next to it, and parallel links writing them into a shared
        # directory fail with "permission denied".
        set_target_properties(${TEST_TARGET} PROPERTIES
            FOLDER "Tests"
            RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/tests/${TEST_TARGET}")
        gtest_discover_tests(${TEST_TARGET} DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 30 TEST_PREFIX ${TEST_TARGET}.)

    endfunction()



    if(WIN32)
        if (BUILD_DX11)
            set_up_trinity_tests(trinity_dx11 dx11)
        endif()

        if (BUILD_DX12)
            set_up_trinity_tests(trinity_dx12 dx12)
        endif()
        set_up_trinity_tests(trinity_stub stub)

    elseif(APPLE)
        if(CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$")
            message(STATUS "Skipping trinity tests on x64 macOS host")
        elseif(BUILD_METAL)
            set_up_trinity_tests(trinity_metal metal)
        endif()
    endif()
endif()
