/**
 *  @file   PandoraMonitoring/src/OpticalTimeController.h
 *
 *  @brief  Header file for the optical hit time controller class.
 */
#ifndef OPTICAL_TIME_CONTROLLER_H
#define OPTICAL_TIME_CONTROLLER_H 1

#include "PandoraMonitoringApi.h"

#include <map>
#include <memory>
#include <vector>

class TEveBoxSet;
class TEveManager;

namespace pandora_monitoring
{

/**
 *  @brief  Control the time-dependent response of optical detectors in the event display.
 */
class OpticalTimeController
{
public:
    /**
     *  @brief  Optical hit information copied from the input hit.
     */
    struct OpticalHitSample
    {
        float m_time; ///< Hit time in us
        float m_pe;   ///< Integrated photoelectron response
    };

    /**
     *  @brief  Cached optical response for a single box (in digit insertion order).
     */
    struct DetectorResponse
    {
        std::vector<OpticalHitSample> m_samples; ///< Optical hits associated with the detector
        std::map<int, float> m_pePerBin;         ///< Non-empty time bins and their PE response
        int m_integratedColor = 0;               ///< Original packed RGBA value
    };

    typedef std::vector<DetectorResponse> DetectorResponseVector;

    /**
     *  @brief  Constructor
     *
     *  @param  pEveManager address of the Eve manager
     *  @param  minDisplayTime the minimum display time for optical hits
     *  @param  maxDisplayTime the maximum display time for optical hits
     */
    explicit OpticalTimeController(TEveManager *const pEveManager, const double minDisplayTime, const double maxDisplayTime);

    /**
     *  @brief  Destructor; stop playback and release the Eve elements
     */
    ~OpticalTimeController();

    /**
     *  @brief  Register a completed optical detector box set
     *
     *  @param  pBoxSet address of the box set
     *  @param  detectors cached responses, in digit insertion order
     *  @param  scale fixed effective PE colour scale for the box set
     *  @param  colorScale linear or logarithmic response scaling
     */
    void AddBoxSet(TEveBoxSet *const pBoxSet, DetectorResponseVector &&detectors, const float scale, const OpHitColorScale colorScale);

    /**
     *  @brief  Show the control panel for the current event, if there are valid timed hits
     */
    void Show();

    /**
     *  @brief  Calculate the packed RGBA value using the optical hit colour scale
     *
     *  @param  pe photoelectron response
     *  @param  scale effective PE colour scale
     *  @param  colorScale linear or logarithmic response scaling
     *
     *  @return packed RGBA value in the format used by TEveDigitSet
     */
    static int GetColor(const float pe, const float scale, const OpHitColorScale colorScale);

private:
    class ControlFrame;

    struct BoxSetResponse
    {
        TEveBoxSet *m_pBoxSet;              ///< Eve-owned box set, protected while registered
        DetectorResponseVector m_detectors; ///< Cached response for each digit
        float m_scale;                      ///< Fixed effective PE colour scale
        OpHitColorScale m_colorScale;       ///< Response scaling convention
    };

    /**
     *  @brief  Rebin cached optical hits; return false for an invalid width or excessive bin count
     */
    bool SetBinWidth(const double binWidth);

    /**
     *  @brief  Display an integrated response (position zero) or a time bin (position one onwards)
     *
     *  @return summed PE across all displayed lists in the selected time bin
     */
    double SetPosition(const int position);

    TEveManager *const m_pEveManager;       ///< Eve manager, not owned
    std::vector<BoxSetResponse> m_boxSets;  ///< Optical box sets for the current event
    std::unique_ptr<ControlFrame> m_pFrame; ///< Owned ROOT control panel
    const double m_minDisplayTime;          ///< Minimum permitted optical hit time in us
    const double m_maxDisplayTime;          ///< Maximum permitted optical hit time in us
    double m_minTime;                       ///< Earliest finite hit time in us
    double m_maxTime;                       ///< Latest finite hit time in us
    double m_binWidth;                      ///< Width of a time bin in us
    int m_nBins;                            ///< Number of time bins
    int m_position;                         ///< Current slider position (zero = all hits)
};

} // namespace pandora_monitoring

#endif // #ifndef OPTICAL_TIME_CONTROLLER_H
