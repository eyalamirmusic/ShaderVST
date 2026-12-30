#include "RecordingRow.h"

#include "RecordingText.h"

namespace ShaderVST
{
using namespace eacp::UI;

namespace
{
constexpr auto gap = 6.f;
constexpr auto lineHeight = 17.f;
constexpr auto buttonHeight = 24.f;
constexpr auto renameWidth = 60.f;
constexpr auto deleteWidth = 54.f;

constexpr auto warningColour = Color {1.f, 0.5f, 0.45f};

std::string describe(const ListedPerformance& entry)
{
    if (entry.isBeingRecorded)
        return "Recording now";

    if (!entry.problem.empty())
        return entry.problem;

    auto length = getClockText(entry.info.getSeconds());
    return entry.info.isComplete ? length : length + ", ended early";
}
} // namespace

RecordingRow::RecordingRow(const ListedPerformance& entryToShow,
                           MovieSession& movies)
    : entry(entryToShow)
    , description(describe(entry))
    , movieControls(movies)
{
    renameButton.onClick = [this] { setMode(Mode::Renaming); };
    deleteButton.onClick = [this] { setMode(Mode::ConfirmingDeletion); };
    confirmButton.onClick = [this] { confirm(); };
    cancelButton.onClick = [this] { setMode(Mode::Shown); };
    nameEditor.onReturnKey = [this](const std::string&) { confirm(); };
    nameEditor.onEscapeKey = [this] { setMode(Mode::Shown); };

    addChildren({movieControls,
                 nameEditor,
                 renameButton,
                 deleteButton,
                 confirmButton,
                 cancelButton});
    refresh(0.0);
    showButtons();
}

bool RecordingRow::canRename() const
{
    return entry.problem.empty() && !entry.isBeingRecorded;
}

bool RecordingRow::canDelete() const
{
    return !entry.isBeingRecorded;
}

bool RecordingRow::hasMovie() const
{
    return movieControls.getState() == MovieControls::State::Ready;
}

float RecordingRow::getWantedHeight() const
{
    return hasMovie() ? heightWithMovie : height;
}

void RecordingRow::show(const ListedPerformance& newEntry)
{
    auto newDescription = describe(newEntry);
    auto hasChanged = newEntry.info.path != entry.info.path
                      || newDescription != description
                      || newEntry.isBeingRecorded != entry.isBeingRecorded;
    entry = newEntry;

    if (!hasChanged)
        return;

    description = newDescription;

    if ((mode == Mode::Renaming && !canRename())
        || (mode == Mode::ConfirmingDeletion && !canDelete()))
        setMode(Mode::Shown);

    showButtons();
}

// Only what is whole or was cut short has something to make a movie of.
void RecordingRow::refresh(double seconds)
{
    if (movieControls.refresh(seconds, entry.info.path, canRename()))
    {
        resized();
        repaint();
    }
}

std::string RecordingRow::getDetail() const
{
    if (mode == Mode::ConfirmingDeletion)
        return hasMovie() ? "Delete it and its movie for good?"
                          : "Delete it for good?";

    if (movieControls.getState() == MovieControls::State::Making)
        return movieControls.getStatus();

    if (hasMovie())
        return getClockText(entry.info.getSeconds()) + "  "
               + movieControls.getStatus();

    return description;
}

void RecordingRow::setMode(Mode newMode)
{
    if (newMode == mode)
        return;

    if (mode == Mode::Renaming)
        nameEditor.giveAwayKeyboardFocus();

    mode = newMode;
    showButtons();

    if (mode == Mode::Renaming)
    {
        nameEditor.setText(entry.info.getName());
        nameEditor.selectAll();
        nameEditor.grabKeyboardFocus();
    }
}

void RecordingRow::confirm()
{
    if (mode == Mode::Renaming)
        onRename(nameEditor.getText());
    else if (mode == Mode::ConfirmingDeletion)
        onDelete();
}

void RecordingRow::showButtons()
{
    auto isShown = mode == Mode::Shown;
    renameButton.setVisible(isShown && canRename());
    deleteButton.setVisible(isShown && canDelete());
    movieControls.setVisible(isShown);
    nameEditor.setVisible(mode == Mode::Renaming);
    confirmButton.setVisible(!isShown);
    cancelButton.setVisible(!isShown);
    confirmButton.setText(mode == Mode::Renaming ? "Rename" : "Delete");
    cancelButton.setText(mode == Mode::Renaming ? "Cancel" : "Keep");
    resized();
    repaint();
}

void RecordingRow::paint(Graphics& g)
{
    auto& theme = getHostTheme();
    g.setColour(theme.get(ThemeKeys::outline));
    g.fillRect({0.f, getHeight() - 1.f, getWidth(), 1.f});

    if (mode == Mode::Renaming)
        return;

    auto area = textArea;
    area.removeFromTop((area.h - 2.f * lineHeight) * 0.5f);

    g.setColour(theme.get(ThemeKeys::text));
    g.drawText(fitText(*this, entry.info.getName(), area.w),
               area.removeFromTop(lineHeight));

    auto isAsking = mode == Mode::ConfirmingDeletion;
    auto isWarning = isAsking || !entry.problem.empty();
    g.setColour(isWarning && !entry.isBeingRecorded ? warningColour
                                                    : theme.get(ThemeKeys::dimText));
    g.drawText(fitText(*this, getDetail(), area.w), area.removeFromTop(lineHeight));
}

// From the right: "Keep" comes where "Delete" was, for a double-click to do no harm.
void RecordingRow::resized()
{
    auto area = getLocalBounds();
    area.h -= 1.f;

    if (hasMovie())
    {
        auto movieArea = area.removeFromBottom(heightWithMovie - height);
        movieControls.setBounds(movieArea.removeFromTop(buttonHeight));
    }

    auto place = [&](Component& button, float width)
    {
        auto slot = area.removeFromRight(width);
        button.setBounds(
            {slot.x, slot.y + (slot.h - buttonHeight) * 0.5f, width, buttonHeight});
        area.removeFromRight(gap);
    };

    if (mode == Mode::Shown)
    {
        if (canDelete())
            place(deleteButton, deleteWidth);

        if (canRename())
            place(renameButton, renameWidth);

        auto width = movieControls.getNarrowestWidth();

        if (width > 0.f && !hasMovie())
            place(movieControls, width);
    }
    else
    {
        place(cancelButton, deleteWidth);
        place(confirmButton, renameWidth);
    }

    textArea = area;
    nameEditor.setBounds(
        {area.x, area.y + (area.h - buttonHeight) * 0.5f, area.w, buttonHeight});
}

} // namespace ShaderVST
