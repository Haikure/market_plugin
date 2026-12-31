#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <utility>
#include <stdexcept>

namespace market {
// Copies share the decision between the UI and the worker publishing the update.
class OperationControl {
public:
    static OperationControl start(std::function<void()> onCommit = {}) {
        OperationControl control;
        control.state = std::make_shared<Shared>(std::move(onCommit));
        return control;
    }
    bool canCancel() const { return state && state->phase.load() == Ready; }
    bool cancelled() const { return state && state->phase.load() == Cancelled; }
    bool cancel() const {
        State expected = Ready;
        return state && state->phase.compare_exchange_strong(expected, Cancelled);
    }
    void checkpoint() const {
        if (cancelled()) throw std::runtime_error("已取消");
    }
    void beginCommit() const {
        State expected = Ready;
        if (!state) return;
        if (state->phase.compare_exchange_strong(expected, Committing)) {
            if (state->onCommit) state->onCommit();
        } else checkpoint();
    }
private:
    enum State { Ready, Cancelled, Committing };
    struct Shared {
        explicit Shared(std::function<void()> notify) : onCommit(std::move(notify)) {}
        std::atomic<State> phase{Ready};
        const std::function<void()> onCommit;
    };
    std::shared_ptr<Shared> state;
};
}
