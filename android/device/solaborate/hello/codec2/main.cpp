// SPDX-License-Identifier: Apache-2.0
//
// android.hardware.media.c2-service-hello: serves the "hello" Codec2 component store over AIDL,
// as AOSP's sample vendor service does (frameworks/av/media/codec2/hal/services).

#define LOG_TAG "android.hardware.media.c2-service-hello"

#include <android-base/logging.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>
#include <codec2/aidl/ComponentStore.h>
#include <minijail.h>
#include <signal.h>

#include "HelloComponentStore.h"

using namespace ::aidl::android::hardware::media::c2;

// AOSP's default policy for Codec2 services, and the syscalls this service adds to it.
static constexpr char kBaseSeccompPolicyPath[] =
        "/vendor/etc/seccomp_policy/android.hardware.media.c2-hello-default-seccomp_policy";
static constexpr char kExtSeccompPolicyPath[] =
        "/vendor/etc/seccomp_policy/android.hardware.media.c2-hello-extended-seccomp_policy";

int main() {
    android::base::InitLogging(nullptr, android::base::LogdLogger(android::base::SYSTEM));
    LOG(INFO) << "starting";

    signal(SIGPIPE, SIG_IGN);
    android::SetUpMinijail(kBaseSeccompPolicyPath, kExtSeccompPolicyPath);

    ABinderProcess_setThreadPoolMaxThreadCount(8);
    ABinderProcess_startThreadPool();

    std::shared_ptr<IComponentStore> store = ndk::SharedRefBase::make<utils::ComponentStore>(
            std::make_shared<android::HelloComponentStore>());
    const std::string instance = std::string() + IComponentStore::descriptor + "/hello";
    binder_status_t status = AServiceManager_addService(store->asBinder().get(), instance.c_str());
    CHECK(status == STATUS_OK) << "cannot register " << instance;

    ABinderProcess_joinThreadPool();
    return EXIT_FAILURE;
}
