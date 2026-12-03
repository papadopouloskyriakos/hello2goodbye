// SPDX-License-Identifier: Apache-2.0

#define LOG_TAG "HelloComponentStore"

#include "HelloComponentStore.h"

#include <C2Config.h>
#include <log/log.h>
#include <media/stagefright/foundation/MediaDefs.h>

#include <string.h>

namespace android {

// HelloAvcEncoder.cpp
std::shared_ptr<C2Component> CreateHelloAvcEncoder(
        c2_node_id_t id, const std::shared_ptr<C2ReflectorHelper>& reflector);
std::shared_ptr<C2ComponentInterface> CreateHelloAvcEncoderInterface(
        c2_node_id_t id, const std::shared_ptr<C2ReflectorHelper>& reflector);

namespace {

constexpr char kAvcEncoderName[] = "c2.hello.h264.encoder";

// Lower ranks come first in MediaCodecList; AOSP's software codecs have 0x200.
constexpr C2Component::rank_t kRank = 0x100;

}  // namespace

HelloComponentStore::Interface::Interface(const std::shared_ptr<C2ReflectorHelper>& reflector)
    : C2InterfaceHelper(reflector) {
    setDerivedInstance(this);
    addParameter(DefineParam(mIonUsage, "ion-usage")
                         .withDefault(new C2StoreIonUsageInfo())
                         .withFields({C2F(mIonUsage, usage).flags({C2MemoryUsage::CPU_READ |
                                                                   C2MemoryUsage::CPU_WRITE}),
                                      C2F(mIonUsage, capacity).inRange(0, UINT32_MAX, 1024),
                                      C2F(mIonUsage, heapMask).any(),
                                      C2F(mIonUsage, allocFlags).flags({}),
                                      C2F(mIonUsage, minAlignment).equalTo(0)})
                         .withSetter(SetIonUsage)
                         .build());
    addParameter(DefineParam(mDmaBufUsage, "dmabuf-usage")
                         .withDefault(C2StoreDmaBufUsageInfo::AllocShared(0))
                         .withFields({C2F(mDmaBufUsage, m.usage)
                                              .flags({C2MemoryUsage::CPU_READ |
                                                      C2MemoryUsage::CPU_WRITE}),
                                      C2F(mDmaBufUsage, m.capacity).inRange(0, UINT32_MAX, 1024),
                                      C2F(mDmaBufUsage, m.allocFlags).flags({}),
                                      C2F(mDmaBufUsage, m.heapName).any()})
                         .withSetter(SetDmaBufUsage)
                         .build());
}

C2R HelloComponentStore::Interface::SetIonUsage(bool mayBlock, C2P<C2StoreIonUsageInfo>& me) {
    (void)mayBlock;
    me.set().heapMask = ~0;
    me.set().allocFlags = 0;
    me.set().minAlignment = 0;
    return C2R::Ok();
}

// Coded frames are read and written by the CPU only: the system heap.
C2R HelloComponentStore::Interface::SetDmaBufUsage(bool mayBlock,
                                                   C2P<C2StoreDmaBufUsageInfo>& me) {
    (void)mayBlock;
    strncpy(me.set().m.heapName, "system", me.v.flexCount());
    me.set().m.allocFlags = 0;
    return C2R::Ok();
}

HelloComponentStore::HelloComponentStore()
    : mReflector(std::make_shared<C2ReflectorHelper>()), mInterface(mReflector) {}

C2String HelloComponentStore::getName() const {
    return "hello";
}

c2_status_t HelloComponentStore::createComponent(C2String name,
                                                 std::shared_ptr<C2Component>* const component) {
    component->reset();
    if (name != kAvcEncoderName) return C2_NOT_FOUND;
    *component = CreateHelloAvcEncoder(mNextId++, mReflector);
    ALOGD("created %s", name.c_str());
    return C2_OK;
}

c2_status_t HelloComponentStore::createInterface(
        C2String name, std::shared_ptr<C2ComponentInterface>* const interface) {
    interface->reset();
    if (name != kAvcEncoderName) return C2_NOT_FOUND;
    *interface = CreateHelloAvcEncoderInterface(mNextId++, mReflector);
    return C2_OK;
}

std::vector<std::shared_ptr<const C2Component::Traits>> HelloComponentStore::listComponents() {
    auto traits = std::make_shared<C2Component::Traits>();
    traits->name = kAvcEncoderName;
    traits->domain = C2Component::DOMAIN_VIDEO;
    traits->kind = C2Component::KIND_ENCODER;
    traits->mediaType = MEDIA_MIMETYPE_VIDEO_AVC;
    traits->rank = kRank;
    return {traits};
}

c2_status_t HelloComponentStore::copyBuffer(std::shared_ptr<C2GraphicBuffer>,
                                            std::shared_ptr<C2GraphicBuffer>) {
    return C2_OMITTED;
}

c2_status_t HelloComponentStore::query_sm(
        const std::vector<C2Param*>& stackParams,
        const std::vector<C2Param::Index>& heapParamIndices,
        std::vector<std::unique_ptr<C2Param>>* const heapParams) const {
    return mInterface.query(stackParams, heapParamIndices, C2_MAY_BLOCK, heapParams);
}

c2_status_t HelloComponentStore::config_sm(
        const std::vector<C2Param*>& params,
        std::vector<std::unique_ptr<C2SettingResult>>* const failures) {
    return mInterface.config(params, C2_MAY_BLOCK, failures);
}

std::shared_ptr<C2ParamReflector> HelloComponentStore::getParamReflector() const {
    return mReflector;
}

c2_status_t HelloComponentStore::querySupportedParams_nb(
        std::vector<std::shared_ptr<C2ParamDescriptor>>* const params) const {
    return mInterface.querySupportedParams(params);
}

c2_status_t HelloComponentStore::querySupportedValues_sm(
        std::vector<C2FieldSupportedValuesQuery>& fields) const {
    return mInterface.querySupportedValues(fields, C2_MAY_BLOCK);
}

}  // namespace android
