/**
 *  @file   PandoraMonitoring/src/OpticalTimeController.cc
 *
 *  @brief  Implementation of the optical hit time controller class.
 */

#include "OpticalTimeController.h"

#include "TEveBoxSet.h"
#include "TEveManager.h"
#include "TGButton.h"
#include "TGClient.h"
#include "TGFrame.h"
#include "TGLabel.h"
#include "TGNumberEntry.h"
#include "TGSlider.h"
#include "TTimer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <sstream>
#include <utility>

namespace pandora_monitoring
{

namespace
{
const double DEFAULT_BIN_WIDTH(50.); // us
const int MAX_TIME_BINS(100000);
const Long_t PLAYBACK_INTERVAL(250); // us
const float PE_THRESHOLD(5.f);       // p.e.
}

//------------------------------------------------------------------------------------------------------------------------------------------

/**
 *  @brief  ROOT control panel; all callbacks are handled on the GUI thread.
 */
class OpticalTimeController::ControlFrame : public TGMainFrame
{
public:
    explicit ControlFrame(OpticalTimeController &controller);
    ~ControlFrame() override;

    Bool_t ProcessMessage(Long_t msg, Long_t parm1, Long_t parm2) override;
    void CloseWindow() override;

private:
    enum WidgetId
    {
        TIME_SLIDER = 1,
        PREVIOUS,
        NEXT,
        PLAY,
        PAUSE,
        ALL_HITS,
        APPLY_WIDTH
    };

    class PlaybackTimer : public TTimer
    {
    public:
        explicit PlaybackTimer(ControlFrame &frame) : TTimer(PLAYBACK_INTERVAL, kTRUE), m_frame(frame)
        {
        }

        Bool_t Notify() override
        {
            m_frame.Advance();
            if (m_frame.m_playing)
                this->Reset();

            return kTRUE;
        }

    private:
        ControlFrame &m_frame;
    };

    void SetPosition(const int position);
    void Advance();
    void Play();
    void Stop();
    void ApplyBinWidth();

    OpticalTimeController &m_controller; ///< Parent controller, not owned
    TGHSlider *m_pSlider;                ///< Time slider, owned by the frame
    TGLabel *m_pTimeLabel;               ///< Current time interval and PE
    TGNumberEntry *m_pBinWidth;          ///< Requested bin width in ns
    TGCheckButton *m_pLoop;              ///< Cyclic playback switch
    PlaybackTimer m_timer;               ///< Synchronous playback timer
    bool m_playing;                      ///< Whether playback is active
};

//------------------------------------------------------------------------------------------------------------------------------------------

OpticalTimeController::ControlFrame::ControlFrame(OpticalTimeController &controller) :
    TGMainFrame(gClient->GetRoot(), 520, 180),
    m_controller(controller),
    m_pSlider(nullptr),
    m_pTimeLabel(nullptr),
    m_pBinWidth(nullptr),
    m_pLoop(nullptr),
    m_timer(*this),
    m_playing(false)
{
    this->SetCleanup(kDeepCleanup);
    this->SetWindowName("Optical Hit Time Controller");

    m_pTimeLabel = new TGLabel(this, "All hits (integrated response)");
    this->AddFrame(m_pTimeLabel, new TGLayoutHints(kLHintsExpandX, 5, 5, 5, 5));

    m_pSlider = new TGHSlider(this, 500, kSlider1 | kScaleDownRight, TIME_SLIDER);
    m_pSlider->Associate(this);
    m_pSlider->SetRange(0, m_controller.m_nBins);
    m_pSlider->SetPosition(0);
    this->AddFrame(m_pSlider, new TGLayoutHints(kLHintsExpandX, 5, 5, 5, 5));

    TGHorizontalFrame *const pButtons = new TGHorizontalFrame(this);
    this->AddFrame(pButtons, new TGLayoutHints(kLHintsExpandX, 5, 5, 2, 2));

    const auto addButton = [this](TGHorizontalFrame *const pRow, const char *const label, const int id)
    {
        TGTextButton *const pButton = new TGTextButton(pRow, label, id);
        pButton->Associate(this);
        pRow->AddFrame(pButton, new TGLayoutHints(kLHintsCenterY, 2, 2, 2, 2));
    };

    addButton(pButtons, "Previous", PREVIOUS);
    addButton(pButtons, "Play", PLAY);
    addButton(pButtons, "Pause", PAUSE);
    addButton(pButtons, "Next", NEXT);
    addButton(pButtons, "All hits", ALL_HITS);

    m_pLoop = new TGCheckButton(pButtons, "Loop");
    m_pLoop->SetState(kButtonDown);
    pButtons->AddFrame(m_pLoop, new TGLayoutHints(kLHintsCenterY, 5, 2, 2, 2));

    TGHorizontalFrame *const pSettings = new TGHorizontalFrame(this);
    this->AddFrame(pSettings, new TGLayoutHints(kLHintsExpandX, 5, 5, 2, 2));
    pSettings->AddFrame(new TGLabel(pSettings, "Bin width (us):"), new TGLayoutHints(kLHintsCenterY, 2, 2, 2, 2));
    m_pBinWidth = new TGNumberEntry(pSettings, m_controller.m_binWidth, 10, -1, TGNumberFormat::kNESReal,
        TGNumberFormat::kNEAPositive);
    pSettings->AddFrame(m_pBinWidth, new TGLayoutHints(kLHintsCenterY, 2, 2, 2, 2));
    addButton(pSettings, "Apply", APPLY_WIDTH);

    this->MapSubwindows();
    this->Resize(520, this->GetDefaultSize().fHeight);
    this->MapWindow();
}

//------------------------------------------------------------------------------------------------------------------------------------------

OpticalTimeController::ControlFrame::~ControlFrame()
{
    this->Stop();
}

//------------------------------------------------------------------------------------------------------------------------------------------

Bool_t OpticalTimeController::ControlFrame::ProcessMessage(Long_t msg, Long_t parm1, Long_t parm2)
{
    if ((GET_MSG(msg) == kC_HSLIDER) && (TIME_SLIDER == parm1))
    {
        if (GET_SUBMSG(msg) == kSL_PRESS)
        {
            this->Stop();
            return kTRUE;
        }

        if (GET_SUBMSG(msg) == kSL_POS)
        {
            this->Stop();
            this->SetPosition(static_cast<int>(parm2));
            return kTRUE;
        }
    }

    if ((GET_MSG(msg) == kC_COMMAND) && (GET_SUBMSG(msg) == kCM_BUTTON))
    {
        switch (parm1)
        {
            case PREVIOUS:
                this->Stop();
                this->SetPosition(std::max(1, m_controller.m_position - 1));
                return kTRUE;
            case NEXT:
                this->Stop();
                this->SetPosition(std::min(m_controller.m_nBins, m_controller.m_position + 1));
                return kTRUE;
            case PLAY:
                this->Play();
                return kTRUE;
            case PAUSE:
                this->Stop();
                return kTRUE;
            case ALL_HITS:
                this->Stop();
                this->SetPosition(0);
                return kTRUE;
            case APPLY_WIDTH:
                this->ApplyBinWidth();
                return kTRUE;
            default:
                break;
        }
    }

    return TGMainFrame::ProcessMessage(msg, parm1, parm2);
}

//------------------------------------------------------------------------------------------------------------------------------------------

void OpticalTimeController::ControlFrame::CloseWindow()
{
    this->Stop();
    this->SetPosition(0);
    this->UnmapWindow();
}

//------------------------------------------------------------------------------------------------------------------------------------------

void OpticalTimeController::ControlFrame::SetPosition(const int position)
{
    const int selectedPosition(std::clamp(position, 0, m_controller.m_nBins));
    const double pe(m_controller.SetPosition(selectedPosition));
    m_pSlider->SetPosition(selectedPosition);

    std::stringstream sstr;
    if (0 == selectedPosition)
    {
        sstr << "All hits (integrated response)";
    }
    else
    {
        const double tLow(m_controller.m_minTime + (selectedPosition - 1) * m_controller.m_binWidth);
        const double tHigh(m_controller.m_minTime + selectedPosition * m_controller.m_binWidth);
        sstr << "Bin " << selectedPosition << "/" << m_controller.m_nBins << ": [" << tLow << ", " << tHigh << ") us; PE=" << pe;
    }

    m_pTimeLabel->SetText(sstr.str().c_str());
    this->Layout();
}

//------------------------------------------------------------------------------------------------------------------------------------------

void OpticalTimeController::ControlFrame::Advance()
{
    if (m_controller.m_position < m_controller.m_nBins)
        this->SetPosition(m_controller.m_position + 1);
    else if (m_pLoop->IsOn())
        this->SetPosition(1);
    else
        this->Stop();
}

//------------------------------------------------------------------------------------------------------------------------------------------

void OpticalTimeController::ControlFrame::Play()
{
    if (m_playing)
        return;

    if ((0 == m_controller.m_position) || (m_controller.m_position == m_controller.m_nBins))
        this->SetPosition(1);

    m_playing = true;
    m_timer.Start(PLAYBACK_INTERVAL, kFALSE);
}

//------------------------------------------------------------------------------------------------------------------------------------------

void OpticalTimeController::ControlFrame::Stop()
{
    m_playing = false;
    m_timer.TurnOff();
}

//------------------------------------------------------------------------------------------------------------------------------------------

void OpticalTimeController::ControlFrame::ApplyBinWidth()
{
    this->Stop();

    if (!m_controller.SetBinWidth(m_pBinWidth->GetNumber()))
    {
        m_pTimeLabel->SetText("Invalid bin width (maximum 100000 bins); previous binning retained");
        this->Layout();
        return;
    }

    m_pSlider->SetRange(0, m_controller.m_nBins);
    this->SetPosition(0);
}

//------------------------------------------------------------------------------------------------------------------------------------------

OpticalTimeController::OpticalTimeController(TEveManager *const pEveManager, const double minDisplayTime, const double maxDisplayTime) :
    m_pEveManager(pEveManager),
    m_minDisplayTime(minDisplayTime),
    m_maxDisplayTime(maxDisplayTime),
    m_minTime(std::numeric_limits<double>::max()),
    m_maxTime(std::numeric_limits<double>::lowest()),
    m_binWidth(DEFAULT_BIN_WIDTH),
    m_nBins(0),
    m_position(0)
{
}

//------------------------------------------------------------------------------------------------------------------------------------------

OpticalTimeController::~OpticalTimeController()
{
    // ATTN: Stop callbacks before releasing any references to Eve elements.
    m_pFrame.reset();

    if (0 != m_position)
        this->SetPosition(0);

    for (const BoxSetResponse &boxSet : m_boxSets)
        boxSet.m_pBoxSet->DecDenyDestroy();
}

//------------------------------------------------------------------------------------------------------------------------------------------

void OpticalTimeController::AddBoxSet(
    TEveBoxSet *const pBoxSet, DetectorResponseVector &&detectors, const float scale, const OpHitColorScale colorScale)
{
    if (detectors.empty())
        return;

    for (std::size_t i = 0; i < detectors.size(); ++i)
    {
        DetectorResponse &detector(detectors.at(i));
        detector.m_integratedColor = pBoxSet->GetDigit(static_cast<int>(i))->fValue;

        for (const OpticalHitSample &sample : detector.m_samples)
        {
            if (!std::isfinite(sample.m_time) || !std::isfinite(sample.m_pe) || (sample.m_pe <= PE_THRESHOLD))
                continue;

            if ((sample.m_time < m_minDisplayTime) || (sample.m_time >= m_maxDisplayTime))
                continue;

            m_minTime = std::min(m_minTime, static_cast<double>(sample.m_time));
            m_maxTime = std::max(m_maxTime, static_cast<double>(sample.m_time));
        }
    }

    m_boxSets.push_back({pBoxSet, std::move(detectors), scale, colorScale});
    pBoxSet->IncDenyDestroy();
}

//------------------------------------------------------------------------------------------------------------------------------------------

void OpticalTimeController::Show()
{
    if (m_pFrame || (m_minTime > m_maxTime))
        return;

    // ATTN: Bound the slider range even for events with a very large time span.
    const double binWidth(std::max(DEFAULT_BIN_WIDTH, (m_maxTime - m_minTime) / (MAX_TIME_BINS - 1)));
    if (this->SetBinWidth(binWidth))
        m_pFrame = std::make_unique<ControlFrame>(*this);
}

//------------------------------------------------------------------------------------------------------------------------------------------

bool OpticalTimeController::SetBinWidth(const double binWidth)
{
    if (!std::isfinite(binWidth) || (binWidth <= 0.) || (m_minTime > m_maxTime) || (m_minTime + binWidth <= m_minTime))
        return false;

    const double lastBin(std::floor((m_maxTime - m_minTime) / binWidth));
    if (!std::isfinite(lastBin) || (lastBin >= MAX_TIME_BINS))
        return false;

    m_binWidth = binWidth;
    m_nBins = static_cast<int>(lastBin) + 1;

    for (BoxSetResponse &boxSet : m_boxSets)
    {
        for (DetectorResponse &detector : boxSet.m_detectors)
        {
            detector.m_pePerBin.clear();
            for (const OpticalHitSample &sample : detector.m_samples)
            {
                if (!std::isfinite(sample.m_time) || !std::isfinite(sample.m_pe) || (sample.m_pe <= 0.f))
                    continue;

                if (sample.m_time < m_minDisplayTime || sample.m_time >= m_maxDisplayTime)
                    continue;

                const double bin(std::floor((static_cast<double>(sample.m_time) - m_minTime) / m_binWidth));
                if ((bin < 0) || (bin >= m_nBins))
                    continue;
                detector.m_pePerBin[static_cast<int>(bin)] += sample.m_pe;
            }
        }
    }

    return true;
}

//------------------------------------------------------------------------------------------------------------------------------------------

double OpticalTimeController::SetPosition(const int position)
{
    m_position = std::clamp(position, 0, m_nBins);
    double totalPE(0.);
    bool redraw(false);

    for (const BoxSetResponse &boxSet : m_boxSets)
    {
        bool changed(false);
        for (std::size_t i = 0; i < boxSet.m_detectors.size(); ++i)
        {
            const DetectorResponse &detector(boxSet.m_detectors.at(i));
            int color(detector.m_integratedColor);

            if (0 != m_position)
            {
                const auto iter(detector.m_pePerBin.find(m_position - 1));
                const float pe((detector.m_pePerBin.end() == iter) ? 0.f : iter->second);
                totalPE += pe;
                color = (pe > 0.f) ? GetColor(pe, boxSet.m_scale, boxSet.m_colorScale) : 0;
            }

            TEveDigitSet::DigitBase_t *const pDigit(boxSet.m_pBoxSet->GetDigit(static_cast<int>(i)));
            if (pDigit->fValue != color)
            {
                pDigit->fValue = color;
                changed = true;
            }
        }

        if (changed)
        {
            boxSet.m_pBoxSet->StampObjProps();
            redraw = true;
        }
    }

    if (redraw)
        m_pEveManager->Redraw3D(kFALSE, kTRUE);

    return totalPE;
}

//------------------------------------------------------------------------------------------------------------------------------------------

int OpticalTimeController::GetColor(const float pe, const float scale, const OpHitColorScale colorScale)
{
    float fraction(0.f);
    if (scale > 0.f)
    {
        if (OPHIT_COLOR_SCALE_LOGARITHMIC == colorScale)
            fraction = std::log1p(pe) / std::log1p(scale);
        else
            fraction = pe / scale;
    }

    fraction = std::isnan(fraction) ? 1.f : std::clamp(fraction, 0.f, 1.f);

    const UChar_t rgba[4] = {255, static_cast<UChar_t>(237.f - fraction * 122.f), static_cast<UChar_t>(209.f - fraction * 209.f),
        static_cast<UChar_t>(100.f + fraction * 155.f)};
    int color(0);
    static_assert(sizeof(color) == sizeof(rgba), "Unexpected TEve RGBA representation");
    std::memcpy(&color, rgba, sizeof(rgba));
    return color;
}

} // namespace pandora_monitoring
