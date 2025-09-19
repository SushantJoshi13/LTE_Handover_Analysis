#include "ns3/core-module.h"
#include "ns3/network-module.h"
#include "ns3/mobility-module.h"
#include "ns3/internet-module.h"
#include "ns3/lte-module.h"
#include "ns3/point-to-point-helper.h"
#include "ns3/applications-module.h"
#include "ns3/config-store-module.h"
#include "ns3/flow-monitor-helper.h"
#include "ns3/radio-environment-map-helper.h"
#include "ns3/buildings-helper.h"
#include "ns3/random-variable-stream.h"

using namespace ns3;

int main(int argc, char *argv[]) {
  std::cout << "Simulation starting..." << std::endl;

  uint32_t numEnbs = 8;
  uint32_t numUesPerEnb = 3;
  uint32_t rngRun = 1;
  std::string handoverAlgo = "A2A4";
  double ueSpeed = 10.0;

  CommandLine cmd;
  cmd.AddValue("handoverAlgo", "Handover algorithm (A2A4 or A3)", handoverAlgo);
  cmd.AddValue("ueSpeed", "UE mobility speed in m/s", ueSpeed);
  cmd.AddValue("RngRun", "Random seed number", rngRun);
  cmd.Parse(argc, argv);

  RngSeedManager::SetRun(rngRun);

  // Create eNB and UE nodes
  NodeContainer enbNodes;
  enbNodes.Create(numEnbs);
  NodeContainer ueNodes;
  ueNodes.Create(numEnbs * numUesPerEnb);

  MobilityHelper enbMobility;

  // Position eNBs in a grid
  Ptr<ListPositionAllocator> enbPosAlloc = CreateObject<ListPositionAllocator> ();
    enbPosAlloc->Add(Vector(0.0,    0.0, 30.0));
    enbPosAlloc->Add(Vector(0.0,  250.0, 30.0));
    enbPosAlloc->Add(Vector(250.0,  0.0, 30.0));
    enbPosAlloc->Add(Vector(250.0,250.0, 30.0));
    enbPosAlloc->Add(Vector(-250.0,   0.0, 30.0));
    enbPosAlloc->Add(Vector(-250.0, 250.0, 30.0));
    enbPosAlloc->Add(Vector(-500.0,   0.0, 30.0));
    enbPosAlloc->Add(Vector(-500.0, 250.0, 30.0));

  enbMobility.SetMobilityModel("ns3::ConstantPositionMobilityModel");
  enbMobility.SetPositionAllocator(enbPosAlloc);
  enbMobility.Install(enbNodes);
  BuildingsHelper::Install(enbNodes);

  Ptr<ListPositionAllocator> uePosAlloc = CreateObject<ListPositionAllocator>();
  for (uint32_t i = 0; i < enbNodes.GetN(); ++i) {
    // Get the eNB's position from its MobilityModel (installed earlier)
    Vector enbPos = enbNodes.Get(i)->GetObject<MobilityModel>()->GetPosition();
    
    // Create a UniformDiscPositionAllocator centered at this eNB's position,
    // with a maximum radius of 100 meters.
    Ptr<UniformDiscPositionAllocator> discAlloc = CreateObjectWithAttributes<UniformDiscPositionAllocator>(
        "X", DoubleValue(enbPos.x),
        "Y", DoubleValue(enbPos.y),
        "rho", DoubleValue(100.0));
    
    // For each eNB, add positions for 'numUesPerEnb' UEs using the disc allocator.
    for (uint32_t j = 0; j < numUesPerEnb; ++j) {
      uePosAlloc->Add(discAlloc->GetNext());
    }
  }
  
  

  MobilityHelper ueMobility;
  ueMobility.SetPositionAllocator(uePosAlloc);
  
  // Use RandomWalk2d for UE movement
  ueMobility.SetMobilityModel("ns3::RandomWalk2dMobilityModel",
                              "Mode", StringValue("Time"),
                              "Time", StringValue("1s"),
                              "Speed", StringValue("ns3::ConstantRandomVariable[Constant=13.0]"),
                              "Bounds", RectangleValue(Rectangle(-900, 650, -400, 650)));
  
  ueMobility.Install(ueNodes);
  BuildingsHelper::Install(ueNodes);


  // Create LTE and EPC helpers
  Ptr<PointToPointEpcHelper> epcHelper = CreateObject<PointToPointEpcHelper>();
  Ptr<LteHelper> lteHelper = CreateObject<LteHelper>();

  lteHelper->SetSchedulerType("ns3::PfFfMacScheduler");
  lteHelper->SetEpcHelper(epcHelper);

  // Install LTE devices
  NetDeviceContainer enbDevs = lteHelper->InstallEnbDevice(enbNodes);
  NetDeviceContainer ueDevs = lteHelper->InstallUeDevice(ueNodes);

  if (handoverAlgo == "A2A4") {
    lteHelper->SetHandoverAlgorithmType("ns3::A2A4RsrqHandoverAlgorithm");
  } else if (handoverAlgo == "A3") {
    lteHelper->SetHandoverAlgorithmType("ns3::A3RsrpHandoverAlgorithm");
  }

  lteHelper->SetHandoverAlgorithmAttribute("ServingCellThreshold", UintegerValue(30));
  lteHelper->SetHandoverAlgorithmAttribute("NeighbourCellOffset", UintegerValue(1));

  // Set eNB transmit power
  Config::SetDefault("ns3::LteEnbPhy::TxPower", DoubleValue(20.0));

  // Set the number of RBs for DL and UL
  lteHelper->SetEnbDeviceAttribute("DlBandwidth", UintegerValue(50));
  lteHelper->SetEnbDeviceAttribute("UlBandwidth", UintegerValue(50));


  // Remote host
  Ptr<Node> pgw = epcHelper->GetPgwNode();
  NodeContainer remoteHostContainer;
  remoteHostContainer.Create(1);
  Ptr<Node> remoteHost = remoteHostContainer.Get(0);
  InternetStackHelper internet;
  internet.Install(remoteHostContainer);

  PointToPointHelper p2ph;
  p2ph.SetDeviceAttribute("DataRate", StringValue("100Gb/s"));
  p2ph.SetChannelAttribute("Delay", StringValue("1ms"));
  NetDeviceContainer internetDevices = p2ph.Install(pgw, remoteHost);
  Ipv4AddressHelper ipv4h;
  ipv4h.SetBase("1.0.0.0", "255.0.0.0");
  Ipv4InterfaceContainer internetIpIfaces = ipv4h.Assign(internetDevices);

  Ipv4StaticRoutingHelper ipv4RoutingHelper;
  Ptr<Ipv4StaticRouting> remoteHostStaticRouting =
      ipv4RoutingHelper.GetStaticRouting(remoteHost->GetObject<Ipv4>());
  remoteHostStaticRouting->AddNetworkRouteTo("7.0.0.0", "255.0.0.0", 1);


  InternetStackHelper stack;
  stack.Install(ueNodes);

  Ipv4InterfaceContainer ueIpIfaces = epcHelper->AssignUeIpv4Address(NetDeviceContainer(ueDevs));

  for (uint32_t i = 0; i < ueNodes.GetN(); ++i) {
    Ptr<NetDevice> dev = ueDevs.Get(i);
    lteHelper->Attach(dev);
    EpsBearer bearer(EpsBearer::GBR_CONV_VOICE);
    lteHelper->ActivateDedicatedEpsBearer(dev, bearer, EpcTft::Default());
    Ipv4Address ip = ueIpIfaces.GetAddress(i);
    std::cout << "UE " << i << " IP Address: " << ip << std::endl;
  }

  // Applications
  uint16_t dlPort = 1234;

  ApplicationContainer serverApps;
  ApplicationContainer clientApps;

  for (uint32_t u = 0; u < ueNodes.GetN(); ++u) {
    UdpServerHelper server(dlPort);
    serverApps.Add(server.Install(ueNodes.Get(u)));

    UdpClientHelper client(ueIpIfaces.GetAddress(u), dlPort);
    client.SetAttribute("MaxPackets", UintegerValue(1000000));
    client.SetAttribute("Interval", TimeValue(MilliSeconds(10)));
    client.SetAttribute("PacketSize", UintegerValue(1500));
    clientApps.Add(client.Install(remoteHost));
  }
  lteHelper->AddX2Interface(enbNodes);

  serverApps.Start(Seconds(0.3));
  clientApps.Start(Seconds(0.3));
  serverApps.Stop(Seconds(10.5));
  clientApps.Stop(Seconds(10.5));

  Ptr<RadioEnvironmentMapHelper> remHelper = CreateObject<RadioEnvironmentMapHelper>();
    remHelper->SetAttribute("ChannelPath", StringValue("/ChannelList/2"));
    remHelper->SetAttribute("OutputFile", StringValue("rem.out"));
    remHelper->SetAttribute("XMin", DoubleValue(-900.0));
    remHelper->SetAttribute("XMax", DoubleValue(650.0));
    remHelper->SetAttribute("YMin", DoubleValue(-400.0));
    remHelper->SetAttribute("YMax", DoubleValue(650.0));
    remHelper->SetAttribute("Z", DoubleValue(1.5));
    remHelper->Install();

Simulator::Stop(Seconds(10.5));
Simulator::Run();
Simulator::Destroy();
  std::cout << "Simulation completed." << std::endl;
  return 0;
}
