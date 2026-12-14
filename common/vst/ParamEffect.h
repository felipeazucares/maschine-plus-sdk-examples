// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

#pragma once

#include "ParamTable.h"

#include "public.sdk/source/vst/vstsinglecomponenteffect.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <span>

namespace lab::vst {

/// The part of a plug-in that follows from its parameter table: the VST3 parameters, their
/// display strings, and the state.
///
/// It derives from SingleComponentEffect, which puts the processor and the edit controller in
/// one object. That is the simplest form of a VST3 plug-in and fits a plug-in without an editor.
/// A subclass adds its buses in initialize() and implements process().
///
/// Threads: the host calls setState() and the controller methods on its UI thread while
/// process() runs on the audio thread. The parameter values are atomics for that reason. Only
/// process() may call applyParameterChanges().
class ParamEffect : public Steinberg::Vst::SingleComponentEffect
{
public:
    /// `params` must outlive the object: pass a table with static storage. At most kMaxParams
    /// rows. `stateMagic` and `stateVersion` are the header fields of State.h.
    ParamEffect(std::span<const ParamSpec> params, uint32_t stateMagic, uint32_t stateVersion);

    Steinberg::tresult PLUGIN_API initialize(Steinberg::FUnknown *context) override;
    Steinberg::tresult PLUGIN_API getParamStringByValue(Steinberg::Vst::ParamID id, Steinberg::Vst::ParamValue value,
                                                        Steinberg::Vst::String128 string) override;
    Steinberg::tresult PLUGIN_API getParamValueByString(Steinberg::Vst::ParamID id, Steinberg::Vst::TChar *string,
                                                        Steinberg::Vst::ParamValue &value) override;
    Steinberg::tresult PLUGIN_API setState(Steinberg::IBStream *state) override;
    Steinberg::tresult PLUGIN_API getState(Steinberg::IBStream *state) override;

protected:
    static constexpr size_t kMaxParams = 32;

    /// The current value of a parameter in its unit, e.g. Hz or seconds. Safe on any thread.
    double plain(Steinberg::Vst::ParamID id) const { return toPlain(params_[id], normalized(id)); }
    double normalized(Steinberg::Vst::ParamID id) const { return values_[id].load(std::memory_order_relaxed); }

    /// Takes the last point of each parameter's queue for this block. The plug-ins smooth their
    /// parameters themselves, so the points inside a block are not applied one by one.
    void applyParameterChanges(Steinberg::Vst::IParameterChanges *changes);

    /// Converts the values of a state that an older version of the plug-in wrote, in place.
    /// `values` holds the stored normalized values by parameter ID, and defaults where the state
    /// had no entry. Return false to refuse the state. The default accepts the values as they
    /// are, which is correct while no stored value has changed its meaning.
    virtual bool migrateState(uint32_t fromVersion, std::span<double> values);

private:
    std::span<const ParamSpec> params_;
    uint32_t stateMagic_;
    uint32_t stateVersion_;
    std::array<std::atomic<double>, kMaxParams> values_{};
};

} // namespace lab::vst
