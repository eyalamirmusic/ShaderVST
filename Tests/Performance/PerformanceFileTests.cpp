#include "PerformanceHelpers.h"

#include <ShaderVST/Performance/ChangeClock.h>
#include <ShaderVST/Performance/PerformanceWriter.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <limits>

using namespace nano;
using namespace ShaderVST;
using namespace ShaderVST::PerformanceFile;

namespace
{
constexpr auto numFrames = 40000;
constexpr auto numPreRoll = 1000;

Start getStart()
{
    return {.format = {48000.0, 1},
            .creationTime = 1000,
            .controls = {{"scene", 0.f, "spectrum"}, {"look.knob", 0.5f, ""}}};
}

// Three pieces of sound, one of silence, and changes among them.
eacp::FilePath writeSample(const TestFolder& folder, bool isFinished)
{
    auto path = folder / "sample.shadervst";
    auto audio = makeNoise(1, numFrames);
    auto silence = PlanarAudio {std::vector<float>(framesPerPiece, 0.f)};
    auto writer = PerformanceWriter {path, getStart()};

    writer.addPreRoll(getPointers(makeNoise(1, numPreRoll, 2)).data(), numPreRoll);
    writer.addAudio(getPointers(audio).data(), numFrames);
    writer.addChange({100, 0, 1.f, "hifi"});
    writer.addChange({30000, 1, 0.75f, ""});
    writer.addAudio(getPointers(silence).data(), framesPerPiece);

    if (isFinished)
        writer.finish();

    return path;
}

Bytes load(const eacp::FilePath& path)
{
    auto text = eacp::Files::readFile(path);
    return {text.begin(), text.end()};
}

void save(const eacp::FilePath& path, const Bytes& bytes)
{
    eacp::Files::writeFile(path, {bytes.data(), static_cast<int>(bytes.size())});
}

void append(Bytes& bytes, const Bytes& more)
{
    bytes.insert(bytes.end(), more.begin(), more.end());
}

struct Content
{
    bool operator==(const Content&) const = default;

    std::int64_t numFrames = 0;
    std::vector<std::uint32_t> samples {};
    std::vector<RecordedControl> controls {};
};

// Through all of it as a renderer would. Throws if damaged.
Content readAll(const eacp::FilePath& path)
{
    constexpr auto step = 800;

    auto reader = PerformanceReader {path};
    auto content = Content {.numFrames = reader.getInfo().numFrames};
    auto audio = std::vector<float>(step);
    auto* channel = audio.data();

    for (auto frame = -reader.getNumPreRollFrames(); frame < content.numFrames;
         frame += step)
    {
        reader.readAudio(frame, step, &channel);

        for (auto sample: audio)
            content.samples.push_back(std::bit_cast<std::uint32_t>(sample));

        for (auto& control: reader.getControls(frame))
            content.controls.push_back(control);
    }

    return content;
}

bool isBeginningOf(const Content& part, const Content& whole)
{
    // The last step of a part may reach past its end, into silence.
    auto numSamples = static_cast<std::size_t>(part.numFrames);
    return part.numFrames <= whole.numFrames
           && std::equal(part.samples.begin(),
                         part.samples.begin()
                             + static_cast<std::ptrdiff_t>(
                                 std::min(numSamples, part.samples.size())),
                         whole.samples.begin());
}

bool isRefused(const eacp::FilePath& path)
{
    return throwsError([&] { PerformanceReader {path}; });
}

Bytes makeBeginning()
{
    auto bytes = makePrologue();
    append(bytes, makePiece({.type = PieceType::Start}, makeStart(getStart())));
    return bytes;
}
} // namespace

auto tReading = test("PerformanceReader/readsAnyPartInAnyOrder") = []
{
    auto folder = TestFolder {};
    auto path = writeSample(folder, true);
    auto reader = PerformanceReader {path};
    auto audio = makeNoise(1, numFrames);
    auto random = std::mt19937 {3};

    check(reader.getInfo().isComplete);
    check(reader.getInfo().getName() == "sample");
    check(reader.getInfo().creationTime == 1000);
    check(reader.getInfo().numFrames == numFrames + framesPerPiece);
    check(reader.getNumPreRollFrames() == numPreRoll);

    for (auto n = 0; n < 200; ++n)
    {
        auto start = std::uniform_int_distribution {0, numFrames - 1}(random);
        auto size = std::uniform_int_distribution {1, numFrames - start}(random);
        auto part = PlanarAudio {
            {audio[0].begin() + start, audio[0].begin() + start + size}};
        check(isSameAudio(part, readAudio(reader, start, size)));

        auto& controls = reader.getControls(start);
        check(controls[0].text == (start < 100 ? "spectrum" : "hifi"));
        check(controls[1].value == (start < 30000 ? 0.5f : 0.75f));
    }

    check(reader.getControls(-1)[0].text == "spectrum");
    check(isSilent(readAudio(reader, numFrames, framesPerPiece + 500)));

    for (auto frame: {std::numeric_limits<std::int64_t>::min(),
                      std::numeric_limits<std::int64_t>::max()})
        check(isSilent(readAudio(reader, frame, 100)));
};

auto tTexts = test("PerformanceReader/findsEveryTextOfAControl") = []
{
    using Texts = std::vector<std::string>;

    auto folder = TestFolder {};
    auto path = writeSample(folder, true);
    check(PerformanceReader {path}.getTexts("scene") == Texts {"spectrum", "hifi"});
    check(PerformanceReader {path}.getTexts("nothing").empty());

    // Not one that only the pre-roll has.
    {
        auto writer = PerformanceWriter {path, getStart()};
        writer.addPreRoll(getPointers(makeNoise(1, numPreRoll, 2)).data(),
                          numPreRoll);
        writer.addChange({0, 0, 2.f, "ink"});
        writer.addChange({500, 0, 3.f, "radial"});
        writer.addChange({900, 0, 2.f, "ink"});
        writer.addAudio(getPointers(makeNoise(1, numFrames)).data(), numFrames);
        writer.finish();
    }

    check(PerformanceReader {path}.getTexts("scene") == Texts {"ink", "radial"});
};

auto tSilence = test("PerformanceWriter/takesNoRoomForSilence") = []
{
    auto folder = TestFolder {};
    auto size = eacp::File {writeSample(folder, true)}.size();
    check(size < (numPreRoll + 3 * framesPerPiece) * sizeof(float) + 1000);
};

auto tTruncated = test("PerformanceReader/opensWhatIsLeftOfACutFile") = []
{
    auto folder = TestFolder {};
    auto path = writeSample(folder, true);
    auto whole = readAll(path);
    auto bytes = load(path);
    auto beginning = makeBeginning().size();
    auto cut = folder / "cut.shadervst";
    auto random = std::mt19937 {5};
    auto lengths = std::vector<std::size_t> {
        0, 1, 11, 12, beginning - 1, beginning, bytes.size() - 1, bytes.size() - 32};
    auto longest = std::int64_t {0};

    for (auto n = 0; n < 300; ++n)
        lengths.push_back(random() % bytes.size());

    for (auto length: lengths)
    {
        save(cut,
             {bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(length)});

        if (length < beginning)
        {
            check(isRefused(cut));
            continue;
        }

        auto part = readAll(cut);
        check(isBeginningOf(part, whole));
        check(!readPerformanceInfo(cut).isComplete);
        check(readPerformanceInfo(cut).numFrames == part.numFrames);
        longest = std::max(longest, part.numFrames);
    }

    check(longest == whole.numFrames);

    // What a computer that went down may leave.
    auto zeros = bytes;
    std::fill(zeros.end() - 40000, zeros.end(), std::uint8_t {0});
    save(cut, zeros);
    check(isBeginningOf(readAll(cut), whole));
    check(readAll(cut).numFrames > 0);
};

auto tFlipped = test("PerformanceReader/noticesEveryDamagedByte") = []
{
    auto folder = TestFolder {};
    auto path = writeSample(folder, true);
    auto whole = readAll(path);
    auto bytes = load(path);
    auto damagedPath = folder / "damaged.shadervst";
    auto random = std::mt19937 {11};
    auto numRefused = 0;

    // Everything around the audio, and a part of that.
    auto positions = std::vector<std::size_t> {};

    for (auto n = std::size_t {0}; n < 200; ++n)
    {
        positions.push_back(n);
        positions.push_back(bytes.size() - 1 - n);
        positions.push_back(random() % bytes.size());
    }

    for (auto position: positions)
    {
        auto damaged = bytes;
        damaged[position] ^= static_cast<std::uint8_t>(1 + random() % 255);
        save(damagedPath, damaged);

        // Damage to the mark of the end only makes the file look unfinished.
        try
        {
            check(readAll(damagedPath) == whole);
            check(position >= bytes.size() - headerSize);
        }
        catch (const std::runtime_error&)
        {
            ++numRefused;
        }
    }

    check(numRefused > 500);
};

auto tGarbage = test("PerformanceReader/survivesGarbage") = []
{
    auto folder = TestFolder {};
    auto bytes = load(writeSample(folder, false));
    auto path = folder / "garbage.shadervst";
    auto random = std::mt19937 {13};

    for (auto n = 0; n < 300; ++n)
    {
        auto damaged = bytes;
        damaged.resize(random() % bytes.size());

        for (auto flips = random() % 20; flips > 0 && !damaged.empty(); --flips)
            damaged[random() % damaged.size()] = static_cast<std::uint8_t>(random());

        save(path, damaged);
        throwsError([&] { readAll(path); });
        throwsError([&] { readPerformanceInfo(path); });
    }

    save(path, Bytes(1000, 0xff));
    check(isRefused(path));
    check(isRefused(folder / "missing.shadervst"));
    check(isRefused(folder.folder.path()));
};

// Pieces whose checksums are right, but which lie.
auto tHostile = test("PerformanceReader/refusesLies") = []
{
    constexpr auto most = std::numeric_limits<std::int64_t>::max();
    constexpr auto least = std::numeric_limits<std::int64_t>::min();

    auto folder = TestFolder {};
    auto path = folder / "hostile.shadervst";
    auto change = [](const Change& content)
    {
        auto payload = Bytes {};
        appendChange(payload, content);
        return payload;
    };

    auto pieces = std::vector<Bytes> {
        makePiece({.type = PieceType::Audio, .frame = least, .count = 10}, {}),
        makePiece({.type = PieceType::Audio, .frame = most, .count = 10}, {}),
        makePiece({.type = PieceType::Audio, .frame = 0, .count = 0xffffffff}, {}),
        makePiece({.type = PieceType::Audio, .frame = 0, .count = 0}, {}),
        makePiece({.type = PieceType::Audio, .frame = 0, .count = 10}, Bytes(39)),
        makePiece({.type = PieceType::Changes, .count = 0xffffffff}, change({})),
        makePiece({.type = PieceType::Changes, .count = 1}, change({.control = 2})),
        makePiece({.type = PieceType::Changes, .count = 1}, change({.frame = -1})),
        makePiece({.type = PieceType::Changes, .count = 1},
                  Bytes(largestPayload + 1)),
        makePiece({.type = PieceType::Start}, makeStart(getStart())),
        makePiece({.type = PieceType::End, .frame = 0}, {})};

    for (auto& piece: pieces)
    {
        auto bytes = makeBeginning();
        append(bytes, piece);

        // Cut short, the file ends before the lie.
        save(path, bytes);
        check(PerformanceReader {path}.getInfo().numFrames == 0);

        append(bytes, makePiece({.type = PieceType::End, .frame = 0}, {}));
        save(path, bytes);
        check(isRefused(path));
    }

    for (auto length: {std::int64_t {5}, most, least})
    {
        auto bytes = makeBeginning();
        append(bytes, makePiece({.type = PieceType::End, .frame = length}, {}));
        save(path, bytes);

        // Only reading it all tells for a length that could be true.
        check(length == 5 ? isRefused(path) : !readPerformanceInfo(path).isComplete);
    }

    auto starts = std::vector<Start>(4, getStart());
    starts[0].format.sampleRate = std::numeric_limits<double>::quiet_NaN();
    starts[1].format.sampleRate = -48000.0;
    starts[2].format.numChannels = 0;
    starts[3].format.numChannels = 1 << 30;

    for (auto& start: starts)
    {
        auto bytes = makePrologue();
        append(bytes, makePiece({.type = PieceType::Start}, makeStart(start)));
        save(path, bytes);
        check(isRefused(path));
    }
};

auto tVersions = test("PerformanceReader/skipsWhatIsNewAndRefusesNewVersions") = []
{
    auto folder = TestFolder {};
    auto path = folder / "newer.shadervst";
    auto bytes = makeBeginning();
    append(bytes, makePiece({.type = static_cast<PieceType>(12345)}, Bytes(77)));
    append(bytes, makePiece({.type = PieceType::Audio, .count = 10}, {}));
    append(bytes, makePiece({.type = PieceType::End, .frame = 10}, {}));
    save(path, bytes);
    check(PerformanceReader {path}.getInfo().numFrames == 10);

    bytes[signature.size()] = version + 1;
    save(path, bytes);

    try
    {
        PerformanceReader {path};
        check(false);
    }
    catch (const std::runtime_error& error)
    {
        check(std::string {error.what()}.find("newer") != std::string::npos);
    }
};

auto tFolder = test("PerformanceFolder/listsAndDeletes") = []
{
    auto folder = TestFolder {};
    auto start = getStart();

    for (auto age: {2, 1, 3})
    {
        start.creationTime = age;
        PerformanceWriter {folder / (std::to_string(age) + ".shadervst"), start}
            .finish();
    }

    save(folder / "bad.shadervst", Bytes(100));
    save(folder / "other.txt", Bytes(100));

    auto listed = listPerformances(folder.folder.path());
    check(listed.size() == 4);
    check(listed[0].info.getName() == "3");
    check(listed[1].info.getName() == "2");
    check(listed[2].info.getName() == "1");
    check(listed[2].problem.empty());
    check(listed[3].info.getName() == "bad");
    check(!listed[3].problem.empty());

    check(deletePerformance(listed[3].info.path));
    check(!deletePerformance(listed[3].info.path));
    check(!deletePerformance(folder / "other.txt"));
    check(folder.count() == 4);
    check(listPerformances(folder / "missing").empty());
};

auto tNames = test("PerformanceFolder/namesRecordingsBySceneAndTime") = []
{
    auto local = std::tm {};
    local.tm_year = 126;
    local.tm_mon = 11;
    local.tm_mday = 28;
    local.tm_hour = 14;
    local.tm_min = 20;
    local.tm_isdst = -1;
    check(makeRecordingName("Spectrum", std::mktime(&local))
          == "Spectrum 2026-12-28 14.20");
};

auto tClock = test("ChangeClock/placesChangesBesideTheirSound") = []
{
    auto clock = ChangeClock {1000.0};
    check(clock.getFrame(0.05, 0) == 0);

    // A block that arrived at 0.1 s, and one of its later pieces.
    clock.setPoint(0.1, 0);
    check(clock.getFrame(0.103, 10) == 3);
    clock.setPoint(0.108, 8);
    check(clock.getFrame(0.105, 10) == 5);

    // The next is late.
    check(clock.getFrame(0.15, 10) == 10);
    check(clock.getFrame(0.102, 10) == 10);

    clock.setPoint(0.5, 500);
    check(clock.getFrame(0.51, 600) == 510);
};
