// SPDX-License-Identifier: LGPL-2.1-or-later
#include "coreaudio/mach_thread_qos.hpp"
#include "dxca/audio_c.h"
#include "generated/system_guards.generated.hpp"

#ifdef __APPLE__
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <mach/thread_policy.h>
#include <pthread/qos.h>
#endif

namespace dxca::coreaudio {

void applyMachThreadQos(uint32_t qosClass, int32_t relativePriority, uint32_t periodUs) noexcept {
#ifdef __APPLE__
  qos_class_t qos = QOS_CLASS_DEFAULT;
  switch (qosClass) {
    case DXCA_THREAD_QOS_UTILITY:
      qos = QOS_CLASS_UTILITY;
      break;
    case DXCA_THREAD_QOS_USER_INITIATED:
      qos = QOS_CLASS_USER_INITIATED;
      break;
    case DXCA_THREAD_QOS_USER_INTERACTIVE:
    case DXCA_THREAD_QOS_REALTIME_AUDIO:
      qos = QOS_CLASS_USER_INTERACTIVE;
      break;
    case DXCA_THREAD_QOS_DEFAULT:
    default:
      qos = QOS_CLASS_DEFAULT;
      break;
  }
  mach_timebase_info_data_t tb{};
  const bool hasTb = (mach_timebase_info(&tb) == KERN_SUCCESS);
  const auto rtPlan = dxca::generated::system_guards::planMachRtPolicy(
      qosClass == DXCA_THREAD_QOS_REALTIME_AUDIO, relativePriority, periodUs, hasTb ? tb.numer : 0u,
      hasTb ? tb.denom : 0u);
  const int relPrio = static_cast<int>(rtPlan.clampedRelPrio);
  // Track per-thread RT policy state so we only invoke THREAD_STANDARD_POLICY when reverting
  // from THREAD_TIME_CONSTRAINT_POLICY. Calling THREAD_STANDARD_POLICY unconditionally opts
  // the thread out of Mach QoS and causes pthread_set_qos_class_self_np() to fail with EPERM.
  thread_local bool sThreadHasRtPolicy = false;
  const mach_port_t selfPort = mach_thread_self();
  if (selfPort != MACH_PORT_NULL) {
    if (rtPlan.useRt) {
      thread_time_constraint_policy_data_t rtPolicy{};
      rtPolicy.period = static_cast<uint32_t>(rtPlan.periodTicks);
      rtPolicy.computation = static_cast<uint32_t>(rtPlan.compTicks);
      rtPolicy.constraint = static_cast<uint32_t>(rtPlan.constraintTicks);
      rtPolicy.preemptible = 1;
      if (thread_policy_set(selfPort, THREAD_TIME_CONSTRAINT_POLICY,
                            reinterpret_cast<thread_policy_t>(&rtPolicy),
                            THREAD_TIME_CONSTRAINT_POLICY_COUNT) == KERN_SUCCESS) {
        sThreadHasRtPolicy = true;
      }
    } else if (sThreadHasRtPolicy) {
      thread_standard_policy_data_t stdPolicy{};
      if (thread_policy_set(selfPort, THREAD_STANDARD_POLICY,
                            reinterpret_cast<thread_policy_t>(&stdPolicy),
                            THREAD_STANDARD_POLICY_COUNT) == KERN_SUCCESS) {
        sThreadHasRtPolicy = false;
      }
    }
    mach_port_deallocate(mach_task_self(), selfPort);
  }
  if (!sThreadHasRtPolicy) {
    (void)pthread_set_qos_class_self_np(qos, relPrio);
  }
#else
  (void)qosClass;
  (void)relativePriority;
  (void)periodUs;
#endif
}

}  // namespace dxca::coreaudio
