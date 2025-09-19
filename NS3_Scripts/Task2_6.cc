#include "ns3/applications-module.h"
#include "ns3/config-store.h"
#include "ns3/core-module.h"
#include "ns3/flow-monitor-module.h"
#include "ns3/internet-module.h"
#include "ns3/lte-module.h"
#include "ns3/mobility-module.h"
#include "ns3/netanim-module.h"
#include "ns3/network-module.h"
#include "ns3/point-to-point-module.h"

#include <cmath> // For log10, pow
#include <fstream>
#include <iostream>
#include <limits> // For numeric_limits
#include <map>
#include <string>
#include <sys/stat.h> // For mkdir
#include <vector>
#include <iomanip> // For std::fixed, std::setprecision

using namespace ns3;

NS_LOG_COMPONENT_DEFINE("Asg2LteHandover");

/**
 * \brief Convert power in Watts to dBm.
 * \param P_W Power in Watts.
 * \return Power in dBm. Returns -infinity for P_W <= 0.
 */
double
WToDbm(double P_W)
{
    if (P_W <= 0)
    {
        // Logically, power cannot be zero or negative on dB scale before infinity.
        // Returning the lowest possible double might be an alternative.
        return -std::numeric_limits<double>::infinity();
    }
    return 10.0 * std::log10(P_W * 1000.0); // Power (mW) = Power (W) * 1000
}

/**
 * \brief Convert power in dBm to Watts.
 * \param P_dBm Power in dBm.
 * \return Power in Watts.
 */
double
DbmToW(double P_dBm)
{
    double P_mW = std::pow(10.0, P_dBm / 10.0);
    return P_mW / 1000.0; // Power (W) = Power (mW) / 1000
}

// --- Structures for In-Memory Data Storage ---
struct RsrpDataPoint
{
    double time;
    uint16_t cellId;
    double rsrpDbm; // Value from trace is already dBm
    double sinrDb;
};

struct ThroughputDataPoint
{
    double time;
    double throughputMbps;
};

// Map: UE IMSI -> Vector of RSRP data points collected during simulation
std::map<uint64_t, std::vector<RsrpDataPoint>> allRsrpData;
// Map: UE IMSI -> Vector of Throughput data points collected during simulation
std::map<uint64_t, std::vector<ThroughputDataPoint>> allThroughputData;

// --- Other Global Variables ---
// Map: UE IMSI -> Total Rx Bytes at PacketSink
std::map<uint64_t, uint64_t> ueTotalRxBytes;
// Map: UE IMSI -> Rx Bytes at last throughput calculation
std::map<uint64_t, uint64_t> ueLastRxBytes;
// Map: UE IMSI -> Handover Count
std::map<uint64_t, uint32_t> handoverCounts;
int countAvg = 0;

// Parameters for Throughput Calculation
Time throughputInterval = MilliSeconds(100); // Calculate throughput every 100ms
bool firstThroughputCalculation = true;

// --- Trace Sink Functions ---

// Stores RSRP data in memory
void
TraceRsrpSinrForUe(uint64_t imsiToLog,
                   uint16_t cellId,
                   uint16_t earfcn,
                   double rsrp,
                   double sinr,
                   uint8_t rankIndicator)
{
    // NOTE: The 'rsrp' value received from the "ReportCurrentCellRsrpSinr"
    //       trace source is ALREADY IN dBm units. No conversion is needed here.
    RsrpDataPoint point;
    point.time = Simulator::Now().GetSeconds();
    point.cellId = cellId;
    point.rsrpDbm = 10 * log10(rsrp) + 30;
    point.sinrDb = sinr;

    // Store in the vector for this UE
    allRsrpData[imsiToLog].push_back(point);
}

// Updates byte counts
void
TracePacketSinkRx(uint64_t imsi, Ptr<const Packet> packet, const Address& address)
{
    ueTotalRxBytes[imsi] += packet->GetSize();
}

// Calculates throughput and stores data point in memory
void
CalculateInstantaneousThroughput()
{
    double intervalSeconds = throughputInterval.GetSeconds();
    double nowSeconds = Simulator::Now().GetSeconds();

    if (firstThroughputCalculation && nowSeconds > 0)
    {
        firstThroughputCalculation = false;
        for (const auto& [imsi, totalBytes] : ueTotalRxBytes)
        {
            ueLastRxBytes[imsi] = totalBytes;
        }
        Simulator::Schedule(throughputInterval, &CalculateInstantaneousThroughput);
        return;
    }

    if (nowSeconds > 0)
    {
        for (const auto& [imsi, currentTotalBytes] : ueTotalRxBytes)
        {
            if (ueLastRxBytes.count(imsi) == 0)
            {
                ueLastRxBytes[imsi] = 0;
            }

            uint64_t bytesThisInterval = currentTotalBytes - ueLastRxBytes[imsi];
            double throughputMbps = (bytesThisInterval * 8.0) / (intervalSeconds * 1000000.0);

            ThroughputDataPoint point;
            point.time = nowSeconds;
            point.throughputMbps = throughputMbps;
            allThroughputData[imsi].push_back(point);

            ueLastRxBytes[imsi] = currentTotalBytes;
        }
    }
    Simulator::Schedule(throughputInterval, &CalculateInstantaneousThroughput);
}

// --- Handover Notification Functions ---

void
NotifyHandoverEndOkUe(std::string context, uint64_t imsi, uint16_t cellid, uint16_t rnti)
{
    handoverCounts[imsi]++; 

    std::cout << Simulator::Now().GetSeconds() << "s " << context << " UE IMSI " << imsi
              << ": HO OK to CellId " << cellid << " with RNTI " << rnti
              << " (Total HOs: " << handoverCounts[imsi] << ")" << std::endl;
}

// Log other HO events if needed for debugging/analysis
void
NotifyHandoverStartUe(std::string context,
                      uint64_t imsi,
                      uint16_t cellid,
                      uint16_t rnti,
                      uint16_t targetCellId)
{
    std::cout << Simulator::Now().GetSeconds() << "s " << context << " UE IMSI " << imsi
              << ": HO START from CellId " << cellid << " (RNTI " << rnti << ") to Target CellId "
              << targetCellId << std::endl;
}

void
NotifyHandoverStartEnb(std::string context,
                       uint64_t imsi,
                       uint16_t cellid,
                       uint16_t rnti,
                       uint16_t targetCellId)
{
    std::cout << Simulator::Now().GetSeconds() << "s " << context << " eNB CellId " << cellid
              << ": HO Start Triggered for UE IMSI " << imsi << " RNTI " << rnti << " to CellId "
              << targetCellId << std::endl;
}

void
NotifyHandoverEndOkEnb(std::string context, uint64_t imsi, uint16_t cellid, uint16_t rnti)
{
    std::cout << Simulator::Now().GetSeconds() << "s " << context << " eNB CellId " << cellid
              << ": HO Complete for UE IMSI " << imsi << " RNTI " << rnti << std::endl;
}

int
RunSimulation(uint64_t seed,
              double speed,
              std::string handoverAlgo,
              double hysteresis,
              double simTime,
              int offset)
{
    // --- Simulation Parameters (from Assignment Table) ---
    uint16_t numberOfEnbs = 8;
    uint16_t uesPerEnb = 3;
    double enbTxPowerDbm = 20.0;
    double uePlacementRadius = 100.0; // meters
    uint32_t dlPacketSize = 1500;     // bytes
    double dlInterval = 0.01;         // seconds (10 ms) -> 1.2 Mbps Data Rate
    uint32_t numRbs = 50;             // Number of Resource Blocks for DL/UL

    uint16_t totalUes = numberOfEnbs * uesPerEnb;
    std::string outputDir = "results";
    std::string filePrefixBase = outputDir + "/" + handoverAlgo + "_speed" +
                                 std::to_string((int)speed) + "_run" + std::to_string(seed);

// Create results directory if it doesn't exist
#if defined(_WIN32) || defined(_WIN64)
    mkdir(outputDir.c_str());
#else
    mkdir(outputDir.c_str(), S_IRWXU | S_IRWXG | S_IROTH | S_IXOTH);
#endif

    // --- RNG Seeding ---
    RngSeedManager::SetSeed(seed);

    // --- LTE/EPC Helpers ---
    Ptr<LteHelper> lteHelper = CreateObject<LteHelper>();
    Ptr<PointToPointEpcHelper> epcHelper = CreateObject<PointToPointEpcHelper>();
    lteHelper->SetEpcHelper(epcHelper);
    lteHelper->SetSchedulerType("ns3::PfFfMacScheduler");
    lteHelper->SetAttribute("PathlossModel", StringValue("ns3::FriisPropagationLossModel"));

    // Configure RB Count (Bandwidth)
    lteHelper->SetEnbDeviceAttribute("DlBandwidth", UintegerValue(numRbs));
    lteHelper->SetEnbDeviceAttribute("UlBandwidth", UintegerValue(numRbs));

    // --- Configure Handover Algorithm ---
    if (handoverAlgo == "A3RSRP")
    {
        lteHelper->SetHandoverAlgorithmType("ns3::A3RsrpHandoverAlgorithm");
        lteHelper->SetHandoverAlgorithmAttribute("Hysteresis", DoubleValue(hysteresis));
        lteHelper->SetHandoverAlgorithmAttribute("TimeToTrigger", TimeValue(MilliSeconds(256)));
        NS_LOG_INFO("Using A3RsrpHandoverAlgorithm");
    }
    else if (handoverAlgo == "A2A4RSRQ")
    {
        lteHelper->SetHandoverAlgorithmType("ns3::A2A4RsrqHandoverAlgorithm");
        lteHelper->SetHandoverAlgorithmAttribute("ServingCellThreshold", UintegerValue(30));
        lteHelper->SetHandoverAlgorithmAttribute("NeighbourCellOffset", UintegerValue(offset));
        NS_LOG_INFO("Using A2A4RsrqHandoverAlgorithm");
    }
    else if (handoverAlgo == "NoOp")
    {
        lteHelper->SetHandoverAlgorithmType("ns3::NoOpHandoverAlgorithm");
        NS_LOG_INFO("Using NoOpHandoverAlgorithm (No Handover)");
    }
    else
    {
        NS_LOG_ERROR("Invalid handover algorithm specified: " << handoverAlgo);
        return 1;
    }

    // --- Core Network Nodes ---
    Ptr<Node> pgw = epcHelper->GetPgwNode();
    NodeContainer remoteHostContainer;
    remoteHostContainer.Create(1);
    Ptr<Node> remoteHost = remoteHostContainer.Get(0);
    InternetStackHelper internet;
    internet.Install(remoteHostContainer);

    // --- P2P Link PGW <-> RemoteHost ---
    PointToPointHelper p2ph;
    p2ph.SetDeviceAttribute("DataRate", DataRateValue(DataRate("1Gbps")));
    p2ph.SetDeviceAttribute("Mtu", UintegerValue(1500));
    p2ph.SetChannelAttribute("Delay", TimeValue(MilliSeconds(10)));
    NetDeviceContainer internetDevices = p2ph.Install(pgw, remoteHost);
    Ipv4AddressHelper ipv4h;
    ipv4h.SetBase("1.0.0.0", "255.0.0.0");
    Ipv4InterfaceContainer internetIpIfaces = ipv4h.Assign(internetDevices);

    // --- Routing ---
    Ipv4StaticRoutingHelper ipv4RoutingHelper;
    Ptr<Ipv4StaticRouting> remoteHostStaticRouting =
        ipv4RoutingHelper.GetStaticRouting(remoteHost->GetObject<Ipv4>());
    remoteHostStaticRouting->AddNetworkRouteTo(Ipv4Address("7.0.0.0"), Ipv4Mask("255.0.0.0"), 1);

    // --- LTE Nodes ---
    NodeContainer ueNodes;
    NodeContainer enbNodes;
    enbNodes.Create(numberOfEnbs);
    ueNodes.Create(totalUes);

    // --- eNB Positioning --- (Cell 1 to 8)
    Ptr<ListPositionAllocator> enbPositionAlloc = CreateObject<ListPositionAllocator>();
    enbPositionAlloc->Add(Vector(0, 125, 0));
    enbPositionAlloc->Add(Vector(250, 125, 0));
    enbPositionAlloc->Add(Vector(500, 125, 0));
    enbPositionAlloc->Add(Vector(750, 125, 0));
    enbPositionAlloc->Add(Vector(0, -125, 0));
    enbPositionAlloc->Add(Vector(250, -125, 0));
    enbPositionAlloc->Add(Vector(500, -125, 0));
    enbPositionAlloc->Add(Vector(750, -125, 0));
    MobilityHelper enbMobility;
    enbMobility.SetMobilityModel("ns3::ConstantPositionMobilityModel");
    enbMobility.SetPositionAllocator(enbPositionAlloc);
    enbMobility.Install(enbNodes);

    // --- UE Positioning and Mobility ---
    MobilityHelper ueMobility;
    ueMobility.SetMobilityModel(
        "ns3::RandomWalk2dMobilityModel",
        "Mode",
        StringValue("Time"),
        "Time",
        StringValue("1s"),
        "Speed",
        StringValue("ns3::ConstantRandomVariable[Constant=" + std::to_string(speed) + "]"),
        "Bounds",
        RectangleValue(Rectangle(-125, 875, -250, 250)));

    // Install mobility on ALL UE nodes FIRST
    ueMobility.Install(ueNodes);

    // Set INITIAL position for each UE
    for (uint16_t i = 0; i < numberOfEnbs; ++i)
    {
        Ptr<Node> enbNode = enbNodes.Get(i);
        Vector enbPos = enbNode->GetObject<MobilityModel>()->GetPosition();
        Ptr<RandomDiscPositionAllocator> discAlloc = CreateObject<RandomDiscPositionAllocator>();
        discAlloc->SetAttribute("X", DoubleValue(enbPos.x));
        discAlloc->SetAttribute("Y", DoubleValue(enbPos.y));
        discAlloc->SetAttribute("Rho",
                                StringValue("ns3::UniformRandomVariable[Min=0|Max=" +
                                            std::to_string(uePlacementRadius) + "]"));

        for (uint16_t j = 0; j < uesPerEnb; ++j)
        {
            uint16_t ueIndex = i * uesPerEnb + j;
            Ptr<Node> ueNode = ueNodes.Get(ueIndex);
            Ptr<MobilityModel> ueMobilityModel = ueNode->GetObject<MobilityModel>();
            if (ueMobilityModel)
            {
                ueMobilityModel->SetPosition(discAlloc->GetNext());
            }
            else
            {
                NS_FATAL_ERROR("Mobility model not found on UE node " << ueIndex
                                                                      << " after installation!");
            }
        }
    }

    // --- Install LTE Devices ---
    Config::SetDefault("ns3::LteEnbPhy::TxPower", DoubleValue(enbTxPowerDbm));
    Config::SetDefault("ns3::LteUePhy::TxPower", DoubleValue(10.0));
    Config::SetDefault("ns3::LteHelper::UseIdealRrc", BooleanValue(false));

    NetDeviceContainer enbLteDevs = lteHelper->InstallEnbDevice(enbNodes);
    NetDeviceContainer ueLteDevs = lteHelper->InstallUeDevice(ueNodes);

    // --- Install IP Stack on UEs ---
    internet.Install(ueNodes);
    Ipv4InterfaceContainer ueIpIfaces =
        epcHelper->AssignUeIpv4Address(NetDeviceContainer(ueLteDevs));

    // Set default route for UEs
    for (uint32_t i = 0; i < ueNodes.GetN(); ++i)
    {
        Ptr<Ipv4StaticRouting> ueStaticRouting =
            ipv4RoutingHelper.GetStaticRouting(ueNodes.Get(i)->GetObject<Ipv4>());
        ueStaticRouting->SetDefaultRoute(epcHelper->GetUeDefaultGatewayAddress(), 1);
    }

    // --- Attach UEs to eNBs ---
    for (uint16_t i = 0; i < numberOfEnbs; ++i)
    {
        for (uint16_t j = 0; j < uesPerEnb; ++j)
        {
            uint16_t ueIndex = i * uesPerEnb + j;
            lteHelper->Attach(ueLteDevs.Get(ueIndex), enbLteDevs.Get(i));
        }
    }

    // --- Install Applications & Connect Traces ---
    uint16_t dlPort = 10000;
    ApplicationContainer clientApps;
    ApplicationContainer serverApps;

    for (uint32_t u = 0; u < totalUes; ++u)
    {
        Ptr<Node> ue = ueNodes.Get(u);
        Ptr<NetDevice> ueLteDevice = ueLteDevs.Get(u);
        Ptr<LteUeNetDevice> ueLteNetDevice = DynamicCast<LteUeNetDevice>(ueLteDevice);
        if (!ueLteNetDevice)
        {
            NS_FATAL_ERROR("Could not cast NetDevice to LteUeNetDevice for UE index " << u);
            return 1;
        }
        uint64_t imsi = ueLteNetDevice->GetImsi();

        // Initialize maps for this UE
        ueTotalRxBytes[imsi] = 0;
        ueLastRxBytes[imsi] = 0;
        handoverCounts[imsi] = 0;
        allRsrpData[imsi] = std::vector<RsrpDataPoint>();
        allThroughputData[imsi] = std::vector<ThroughputDataPoint>();

        dlPort++;

        // Downlink UDP Application
        PacketSinkHelper dlPacketSinkHelper("ns3::UdpSocketFactory",
                                            InetSocketAddress(Ipv4Address::GetAny(), dlPort));
        serverApps.Add(dlPacketSinkHelper.Install(ue));
        UdpClientHelper dlClient(ueIpIfaces.GetAddress(u), dlPort);
        dlClient.SetAttribute("MaxPackets", UintegerValue(0));
        dlClient.SetAttribute("Interval", TimeValue(Seconds(dlInterval)));
        dlClient.SetAttribute("PacketSize", UintegerValue(dlPacketSize));
        clientApps.Add(dlClient.Install(remoteHost));

        // Connect PacketSink Rx trace
        Ptr<PacketSink> sink = DynamicCast<PacketSink>(serverApps.Get(serverApps.GetN() - 1));
        if (sink)
        {
            sink->TraceConnectWithoutContext("Rx", MakeBoundCallback(&TracePacketSinkRx, imsi));
        }
        else
        {
            NS_LOG_ERROR("Could not get PacketSink for UE " << imsi);
        }

        // Connect RSRP Trace
        if (ueLteNetDevice)
        {
            Ptr<LteUePhy> lteUePhy = ueLteNetDevice->GetPhy();
            if (lteUePhy)
            {
                if (!lteUePhy->TraceConnectWithoutContext(
                        "ReportCurrentCellRsrpSinr",
                        MakeBoundCallback(&TraceRsrpSinrForUe, imsi)))
                {
                    NS_LOG_ERROR("Failed to connect RSRP trace directly for UE " << u << " (IMSI "
                                                                                 << imsi << ")");
                }
            }
            else
            {
                NS_LOG_ERROR("Could not get LteUePhy object for UE " << u << " (IMSI " << imsi
                                                                     << ")");
            }
        }
    }

    // Start applications
    serverApps.Start(Seconds(0.2));
    clientApps.Start(Seconds(0.2));
    clientApps.Stop(Seconds(simTime - 0.1));

    // --- X2 Interface ---
    lteHelper->AddX2Interface(enbNodes);

    // --- Connect Handover Traces ---
    Config::Connect("/NodeList/*/DeviceList/*/LteEnbRrc/HandoverStart",
                    MakeCallback(&NotifyHandoverStartEnb));
    Config::Connect("/NodeList/*/DeviceList/*/LteUeRrc/HandoverStart",
                    MakeCallback(&NotifyHandoverStartUe));
    Config::Connect("/NodeList/*/DeviceList/*/LteEnbRrc/HandoverEndOk",
                    MakeCallback(&NotifyHandoverEndOkEnb));
    Config::Connect("/NodeList/*/DeviceList/*/LteUeRrc/HandoverEndOk",
                    MakeCallback(&NotifyHandoverEndOkUe));

    // --- Schedule Throughput Calculation ---
    Simulator::Schedule(Seconds(0.2) + throughputInterval, &CalculateInstantaneousThroughput);

    // --- Simulation Run ---
    NS_LOG_INFO("Starting simulation for " << simTime << " seconds...");
    Simulator::Stop(Seconds(simTime));
    Simulator::Run();
    NS_LOG_INFO("Simulation finished.");

    // ****** Calculate and Print Aggregate System Throughput ******
    uint64_t totalSystemBytes = 0;
    if (!ueTotalRxBytes.empty()) {
        for (const auto& pair : ueTotalRxBytes) {
            totalSystemBytes += pair.second; // Sum bytes from all UEs tracked
        }
    } else {
        NS_LOG_WARN("ueTotalRxBytes map is empty after simulation. No bytes recorded.");
    }


    double aggregateThroughputMbps = 0;
    double appStartTime = 0.2;
    double effectiveSimTime = simTime - appStartTime;

    // Ensure effectiveSimTime is positive to avoid division by zero or negative time
    if (effectiveSimTime <= 0) {
        effectiveSimTime = simTime;
         if (simTime <= 0) { 
             effectiveSimTime = 1.0;
             NS_LOG_WARN("Simulation time is zero or less. Throughput calculation might be meaningless.");
         }
    }

    if (totalSystemBytes > 0 && effectiveSimTime > 0) {
         // Convert total bytes over the effective time to Megabits per second
        aggregateThroughputMbps = (static_cast<double>(totalSystemBytes) * 8.0) / (effectiveSimTime * 1e6);
    }

    std::cout << "\n========================================" << std::endl;
    std::cout << "           RUN RESULT SUMMARY"           << std::endl;
    std::cout << "----------------------------------------" << std::endl;
    std::cout << "  Algorithm:          " << handoverAlgo << std::endl;
    std::cout << "  Speed (m/s):        " << speed << std::endl;
    std::cout << "  Seed:               " << seed << std::endl;
    if (handoverAlgo == "A3RSRP")   std::cout << "  Hysteresis (dB):    " << hysteresis << std::endl;
    if (handoverAlgo == "A2A4RSRQ") std::cout << "  Offset:             " << offset << std::endl;
    std::cout << "  Sim Time (s):       " << simTime << std::endl;
    std::cout << "  Effective Time (s): " << std::fixed << std::setprecision(2) << effectiveSimTime << std::endl;
    std::cout << "  Total System Bytes: " << totalSystemBytes << std::endl;
    std::cout << "----------------------------------------" << std::endl;
    std::cout << "  AGGREGATE THROUGHPUT: " << std::fixed << std::setprecision(4)
              << aggregateThroughputMbps << " Mbps" << std::endl;
    std::cout << "========================================\n" << std::endl;

    // 1. Find UE with maximum handovers
    uint64_t maxHoUeImsi = 0;
    uint32_t maxHoCount = 0;
    bool ueFound = false;

    NS_LOG_INFO("--- Final Handover Counts ---");
    if (handoverCounts.empty())
    {
        NS_LOG_WARN("No successful handovers were recorded for any UE.");
        // Default to the first UE if no handovers occurred
        if (ueLteDevs.Begin() != ueLteDevs.End())
        { // Correct check for non-empty container
            Ptr<LteUeNetDevice> firstUeDevice =
                DynamicCast<LteUeNetDevice>(*ueLteDevs.Begin()); 
            if (firstUeDevice)
            {
                maxHoUeImsi = firstUeDevice->GetImsi();
                ueFound = true;
                NS_LOG_WARN("Defaulting to first UE IMSI " << maxHoUeImsi
                                                           << " as no handovers occurred.");
            }
        }
    }
    else
    {
        for (const auto& [imsi, count] : handoverCounts)
        {
            std::cout << "UE IMSI " << imsi << ": " << count << " handovers" << std::endl;
            if (count >= maxHoCount)
            {
                maxHoCount = count;
                maxHoUeImsi = imsi;
                ueFound = true;
            }
        }
        if (maxHoCount == 0 && ueFound)
        {
            NS_LOG_WARN("No actual handovers occurred. Using last UE found (IMSI "
                        << maxHoUeImsi << ") which had 0 HOs.");
        }
    }

    uint32_t totalHandoversThisRun = 0;
    for (const auto& [imsi, count] : handoverCounts)
    {
        totalHandoversThisRun += count;
    }

    countAvg += totalHandoversThisRun;

    // 2. Write data for the selected UE to files
    if (!ueFound)
    {
        NS_LOG_ERROR("Could not identify a UE (either no UEs or error in HO counting). Cannot "
                     "generate files.");
    }
    else
    {
        NS_LOG_INFO("UE selected for file output: IMSI " << maxHoUeImsi << " (" << maxHoCount
                                                         << " handovers)");

        std::string finalRsrpFilename =
            filePrefixBase + "_rsrp_maxHO_ue" + std::to_string(maxHoUeImsi) + ".dat";
        std::string finalThroughputFilename =
            filePrefixBase + "_throughput_maxHO_ue" + std::to_string(maxHoUeImsi) + ".dat";

        std::ofstream finalRsrpFile(finalRsrpFilename.c_str());
        std::ofstream finalThroughputFile(finalThroughputFilename.c_str());

        // Write RSRP data
        if (!finalRsrpFile.is_open())
        {
            NS_LOG_ERROR("Could not open final RSRP file: " << finalRsrpFilename);
        }
        else
        {
            finalRsrpFile << "# Data for Selected UE (IMSI: " << maxHoUeImsi
                          << ", Max HOs: " << maxHoCount << ")" << std::endl;
            finalRsrpFile << "# Time(s)\tCellID\tRSRP(dBm)\tSINR(dB)" << std::endl;
            if (allRsrpData.count(maxHoUeImsi))
            {
                for (const auto& point : allRsrpData.at(maxHoUeImsi))
                {
                    finalRsrpFile << point.time << "\t" << point.cellId << "\t" << point.rsrpDbm
                                  << "\t" << point.sinrDb << std::endl;
                }
            }
            else
            {
                NS_LOG_WARN("No RSRP data recorded for UE IMSI: " << maxHoUeImsi);
            }
            finalRsrpFile.close();
            NS_LOG_INFO("Written RSRP data to: " << finalRsrpFilename);
        }

        // Write Throughput data
        if (!finalThroughputFile.is_open())
        {
            NS_LOG_ERROR("Could not open final Throughput file: " << finalThroughputFilename);
        }
        else
        {
            finalThroughputFile << "# Data for Selected UE (IMSI: " << maxHoUeImsi
                                << ", Max HOs: " << maxHoCount << ")" << std::endl;
            finalThroughputFile << "# Time(s)\tInstThroughput(Mbps)" << std::endl;
            if (allThroughputData.count(maxHoUeImsi))
            {
                for (const auto& point : allThroughputData.at(maxHoUeImsi))
                {
                    finalThroughputFile << point.time << "\t" << point.throughputMbps << std::endl;
                }
            }
            else
            {
                NS_LOG_WARN("No Throughput data recorded for UE IMSI: " << maxHoUeImsi);
            }
            finalThroughputFile.close();
            NS_LOG_INFO("Written Throughput data to: " << finalThroughputFilename);
        }
    }

    // Clear global data structures
    allRsrpData.clear();
    allThroughputData.clear();
    handoverCounts.clear();
    ueTotalRxBytes.clear();
    ueLastRxBytes.clear();
    firstThroughputCalculation = true;

    Simulator::Destroy();
    return 0;
}

// --- Main Simulation ---
int
main(int argc, char* argv[])
{
    // --- Command Line Arguments ---
    std::string handoverAlgo = "A3RSRP"; // Default as per Graph 2 requirement
    double speed = 10.0;                 // m/s (default)
    uint32_t rngRun = 1;                 // Default seed run
    double hysteresis = 3.0;             // Default hysteresis value for A3 algorithm
    double simTime = 10.0;
    int offset = 1;

    CommandLine cmd(__FILE__);
    cmd.AddValue("handoverAlgo", "Handover Algorithm (A3RSRP, A2A4RSRQ, NoOp)", handoverAlgo);
    cmd.AddValue("speed", "UE speed in m/s (10, 50, 100)", speed);
    cmd.AddValue("rngRun", "RNG Run number (for seeding)", rngRun);
    cmd.AddValue("simTime", "Simulation time in seconds", simTime);
    cmd.AddValue("hysteresis", "Hysteresis value for A3RSRP (in dB)", hysteresis);
    cmd.AddValue("offset", "Offset for A2A4RSRQ (in dB)", offset);
    cmd.Parse(argc, argv);

    for (uint32_t seed = rngRun; seed < rngRun + 5; seed++)
    {
        RunSimulation(seed, speed, handoverAlgo, hysteresis, simTime, offset);
    }

    if (handoverAlgo == "A3RSRP")
    {
        std::cout << "Avg No. of Handovers for speed " << speed << " and Hystersis: " << hysteresis
                  << " is: " << countAvg/5.0 << std::endl;
    }
    else if (handoverAlgo == "A2A4RSRQ")
    {
        std::cout << "Avg No. of Handovers for speed " << speed << " and Offset: " << offset
                  << " is: " << countAvg/5.0 << std::endl;
    }
    return 0;
}