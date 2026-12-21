#pragma once
#include <QUndoCommand>
#include <functional>

// Callbacks own affected model values and stable IDs, never table-item pointers.
class EditCommand final : public QUndoCommand {
public:
    EditCommand(const QString &label, std::function<void()> redo,
                std::function<void()> undo)
        : QUndoCommand(label), forward(std::move(redo)), backward(std::move(undo)) {}
    void redo() override { forward(); }
    void undo() override { backward(); }
private:
    std::function<void()> forward, backward;
};
