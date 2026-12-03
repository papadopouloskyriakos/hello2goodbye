// SPDX-License-Identifier: Apache-2.0
//
// Codec2 component store "hello": the HELLO's own hardware codec components (so far the H.264
// encoder). The H.264 decoder lives in the Firefly port's store ("firefly").

#pragma once

#include <C2Component.h>
#include <C2Config.h>
#include <util/C2InterfaceHelper.h>

#include <atomic>
#include <memory>

namespace android {

class HelloComponentStore : public C2ComponentStore {
public:
    HelloComponentStore();
    ~HelloComponentStore() override = default;

    C2String getName() const override;
    c2_status_t createComponent(C2String name,
                                std::shared_ptr<C2Component>* const component) override;
    c2_status_t createInterface(C2String name,
                                std::shared_ptr<C2ComponentInterface>* const interface) override;
    std::vector<std::shared_ptr<const C2Component::Traits>> listComponents() override;
    c2_status_t copyBuffer(std::shared_ptr<C2GraphicBuffer> src,
                           std::shared_ptr<C2GraphicBuffer> dst) override;
    c2_status_t query_sm(const std::vector<C2Param*>& stackParams,
                         const std::vector<C2Param::Index>& heapParamIndices,
                         std::vector<std::unique_ptr<C2Param>>* const heapParams) const override;
    c2_status_t config_sm(const std::vector<C2Param*>& params,
                          std::vector<std::unique_ptr<C2SettingResult>>* const failures) override;
    std::shared_ptr<C2ParamReflector> getParamReflector() const override;
    c2_status_t querySupportedParams_nb(
            std::vector<std::shared_ptr<C2ParamDescriptor>>* const params) const override;
    c2_status_t querySupportedValues_sm(
            std::vector<C2FieldSupportedValuesQuery>& fields) const override;

private:
    // Store-wide parameters: how linear (output) buffers are allocated.
    class Interface : public C2InterfaceHelper {
    public:
        explicit Interface(const std::shared_ptr<C2ReflectorHelper>& reflector);

    private:
        static C2R SetIonUsage(bool mayBlock, C2P<C2StoreIonUsageInfo>& me);
        static C2R SetDmaBufUsage(bool mayBlock, C2P<C2StoreDmaBufUsageInfo>& me);
        std::shared_ptr<C2StoreIonUsageInfo> mIonUsage;
        std::shared_ptr<C2StoreDmaBufUsageInfo> mDmaBufUsage;
    };

    std::shared_ptr<C2ReflectorHelper> mReflector;
    Interface mInterface;
    std::atomic<c2_node_id_t> mNextId{1};
};

}  // namespace android
