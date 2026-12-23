#include "DeriviaCore/WorldGen/CellSimulation.hpp"
#include "DeriviaCore/WorldGen/WorldProjection.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <unordered_map>

namespace Derivia::WorldGen
{
CellSimulationResult RunCellSimulation(const Math::SurfaceGrid& grid,
                                       const Geo::PlanetarySurface& surface,
                                       const PlanetDerivedData& derived,
                                       const WorldTerrainContext& tctx,
                                       const WorldGenCatalogs* wgPtr,
                                       double radiusMeters,
                                       double horizontalScale,
                                       double verticalScale,
                                       std::uint64_t planetSeed,
                                       const CellSimulationParams& params)
{
  CellSimulationResult out{};
  if (surface.cells.empty() || grid.Size() <= 0)
  {
    out.error = "World is not generated yet.";
    return out;
  }

  const int safeOrigin = std::clamp(params.originCellId, 0, grid.Size() - 1);
  const double vScale = std::max(1.0, verticalScale);
  const double hScale = std::max(1.0, horizontalScale);
  const std::uint64_t regionSeed = params.seed != 0 ? params.seed : (planetSeed ^ (static_cast<std::uint64_t>(safeOrigin) * 2654435761ULL));
  const auto frame = BuildTangentFrame(grid, safeOrigin, radiusMeters, hScale);

  const double areaM2 = grid.SolidAngle(safeOrigin) * (radiusMeters / hScale) * (radiusMeters / hScale);
  const double cellDiamM = std::clamp(2.0 * std::sqrt(std::max(1.0, areaM2) / std::numbers::pi), 2000.0, 24000.0);

  const bool wantConnected = (params.simMode == "connected_cells") || (params.simMode == "river_sim" && params.connected);
  const bool wantRiverSim = (params.simMode == "river_sim") || params.enableRiverSim;

  double effSpan = params.spanM;
  if (effSpan <= 1.0)
    effSpan = wantConnected ? std::clamp(cellDiamM * 2.55, 8192.0, 30000.0) : std::clamp(cellDiamM * 1.42, 4096.0, 18000.0);
  effSpan = std::clamp(effSpan, 512.0, 32768.0);
  const int res = std::clamp(params.resolution, 24, 104);
  const int stride = res + 1;
  const int nVerts = stride * stride;
  const double step = effSpan / static_cast<double>(res);
  const double x0 = -effSpan * 0.5;
  const double z0 = -effSpan * 0.5;

  out.safeOrigin = safeOrigin;
  out.effSpanM = effSpan;
  out.res = res;
  out.stride = stride;
  out.stepM = step;
  out.x0 = x0;
  out.z0 = z0;
  out.cellDiamM = cellDiamM;
  out.neighborCount = static_cast<int>(grid.Neighbors(safeOrigin).size());

  out.heights.assign(nVerts, 0.0);
  out.waterMask.assign(nVerts, 0.0);
  out.flowMask.assign(nVerts, 0.0);
  out.talusMask.assign(nVerts, 0.0);
  out.macroGrid.resize(nVerts);

  const bool hasGraph = !params.graphJson.empty();
  const auto sampler = MakeRuleGraphMacroSampler(tctx, frame, regionSeed);

  if (!wantConnected && hasGraph)
  {
    const auto gres = RuleGraphEngine::EvaluateGraph(params.graphJson, safeOrigin, 0.0, 0.0, effSpan, res, params.seed, "", sampler, vScale);
    if (!gres.ok)
    {
      out.error = gres.errors.empty() ? "Graph evaluation failed" : gres.errors.front();
      return out;
    }
    out.heights = gres.heights;
    out.macroGrid = gres.macroGrid;
    if (gres.hasWaterMask && gres.waterMask.size() == static_cast<size_t>(nVerts))
      out.waterMask = gres.waterMask;
    if (gres.hasFlowMask && gres.flowMask.size() == static_cast<size_t>(nVerts))
      out.flowMask = gres.flowMask;
    if (gres.hasTalusMask && gres.talusMask.size() == static_cast<size_t>(nVerts))
      out.talusMask = gres.talusMask;
  }
  else
  {
    std::vector<int> clusterCells;
    clusterCells.push_back(safeOrigin);
    for (int nb : grid.Neighbors(safeOrigin))
      clusterCells.push_back(nb);

    struct ClusterCellInfo
    {
      int cellId = 0;
      double cx = 0.0, cz = 0.0;
      int graphSlot = -1;
      MacroCellSample styleSample{};
    };
    std::vector<ClusterCellInfo> cInfos;
    std::vector<std::string> uniqueGraphs;
    std::unordered_map<std::string, int> graphSlotMap;
    auto internGraph = [&](const std::string& g) -> int
    {
      if (g.empty())
        return -1;
      auto it = graphSlotMap.find(g);
      if (it != graphSlotMap.end())
        return it->second;
      const int idx = static_cast<int>(uniqueGraphs.size());
      uniqueGraphs.push_back(g);
      graphSlotMap[g] = idx;
      return idx;
    };

    for (int cid : clusterCells)
    {
      ClusterCellInfo ci;
      ci.cellId = cid;
      ProjectSphereToLocal(frame, grid.Center(cid).normalized(), ci.cx, ci.cz);
      std::string gStr;
      if (cid == safeOrigin && params.overrideCenterGraph && hasGraph)
      {
        gStr = params.graphJson;
      }
      else if (wgPtr && cid >= 0 && cid < static_cast<int>(derived.cellLandformPrimary.size()))
      {
        const int rIdx = derived.cellLandformPrimary[cid];
        if (rIdx >= 0 && rIdx < static_cast<int>(wgPtr->competition.rules.size()))
        {
          if (const auto* lfDef = FindLandformById(*wgPtr, wgPtr->competition.rules[rIdx].landformId))
            gStr = lfDef->terrainGraphJson;
        }
      }
      ci.graphSlot = internGraph(gStr);
      ci.styleSample = sampler(ci.cx, ci.cz);
      cInfos.push_back(ci);
    }

    std::vector<GraphEvalResult> evals(uniqueGraphs.size());
    for (size_t gi = 0; gi < uniqueGraphs.size(); ++gi)
      evals[gi] = RuleGraphEngine::EvaluateGraph(uniqueGraphs[gi], safeOrigin, 0.0, 0.0, effSpan, res, params.seed, "", sampler, vScale);

    bool hasMacro = false;
    for (const auto& evG : evals)
    {
      if (evG.ok && evG.macroGrid.size() == static_cast<size_t>(nVerts))
      {
        out.macroGrid = evG.macroGrid;
        hasMacro = true;
        break;
      }
    }
    if (!hasMacro)
    {
      for (int iz = 0; iz < stride; ++iz)
        for (int ix = 0; ix < stride; ++ix)
          out.macroGrid[iz * stride + ix] = sampler(x0 + ix * step, z0 + iz * step);
    }

    const double blendSigma = std::max(600.0, cellDiamM * 0.24);
    const double inv2Sig2 = 1.0 / (2.0 * blendSigma * blendSigma);
    for (int iz = 0; iz < stride; ++iz)
    {
      const double wz = z0 + iz * step;
      for (int ix = 0; ix < stride; ++ix)
      {
        const double wx = x0 + ix * step;
        const int idx = iz * stride + ix;
        double minD2 = 1e30;
        for (const auto& ci : cInfos)
        {
          const double d2 = (wx - ci.cx) * (wx - ci.cx) + (wz - ci.cz) * (wz - ci.cz);
          minD2 = std::min(minD2, d2);
        }
        double wSum = 0.0, hSum = 0.0, wmSum = 0.0;
        float sr = 0.0f, sg = 0.0f, sb = 0.0f;
        for (const auto& ci : cInfos)
        {
          const double d2 = (wx - ci.cx) * (wx - ci.cx) + (wz - ci.cz) * (wz - ci.cz);
          const double w = std::exp(-(d2 - minD2) * inv2Sig2);
          if (w < 1e-4)
            continue;
          double hCell = out.macroGrid[idx].signedPlayableY;
          double wmCell = out.macroGrid[idx].riverMask;
          if (ci.graphSlot >= 0 && evals[ci.graphSlot].ok && evals[ci.graphSlot].heights.size() == static_cast<size_t>(nVerts))
          {
            hCell = evals[ci.graphSlot].heights[idx];
            if (evals[ci.graphSlot].hasWaterMask && evals[ci.graphSlot].waterMask.size() == static_cast<size_t>(nVerts))
              wmCell = std::max(wmCell, evals[ci.graphSlot].waterMask[idx]);
          }
          wSum += w;
          hSum += hCell * w;
          wmSum += wmCell * w;
          sr += ci.styleSample.surfR * static_cast<float>(w);
          sg += ci.styleSample.surfG * static_cast<float>(w);
          sb += ci.styleSample.surfB * static_cast<float>(w);
        }
        const double invW = wSum > 1e-9 ? (1.0 / wSum) : 1.0;
        out.heights[idx] = hSum * invW;
        out.waterMask[idx] = std::clamp(wmSum * invW, 0.0, 1.0);
        out.macroGrid[idx].surfR = sr * static_cast<float>(invW);
        out.macroGrid[idx].surfG = sg * static_cast<float>(invW);
        out.macroGrid[idx].surfB = sb * static_cast<float>(invW);
      }
    }
  }

  // Apply planetary tectonic GeoEdifices (sparse volcanoes, calderas, 1D island arcs, guyot chains, coral atolls)
  if (!derived.placedEdifices.empty())
  {
    for (int iz = 0; iz < stride; ++iz)
    {
      const double wz = z0 + iz * step;
      for (int ix = 0; ix < stride; ++ix)
      {
        const double wx = x0 + ix * step;
        const int idx = iz * stride + ix;
        float rMask = static_cast<float>(out.waterMask[idx]);
        float lMask = 0.0f;
        double lWaterY = 0.0;
        ApplyGeoEdificesToPoint(tctx, frame, wx, wz, out.macroGrid[idx].macroElevM, out.heights[idx], rMask, lMask, lWaterY);
        out.waterMask[idx] = std::max(out.waterMask[idx], static_cast<double>(std::max(rMask, lMask)));
      }
    }
  }

  const int pdeSteps = (params.pdeSteps >= 0) ? std::clamp(params.pdeSteps, 0, 120) : (wantRiverSim ? 18 : 0);
  const int swSteps = std::clamp(params.swSteps, 0, 100);
  out.pdeStepsUsed = pdeSteps;
  out.swStepsUsed = swSteps;
  out.erosionField.assign(nVerts, 0.0);

  if (pdeSteps > 0)
  {
    Solvers::StreamPowerParams sp{};
    sp.iterations = pdeSteps;
    sp.dt = params.pdeDt;
    sp.upliftRate = params.pdeUplift;
    sp.erodibilityK = params.pdeK;
    sp.diffusionD = params.pdeDiff;
    sp.pinBoundary = true;
    const auto spRes = Solvers::SolveStreamPowerPDE(out.heights, stride, step, sp);
    out.heights = spRes.height;
    out.erosionField = spRes.erosionMask;
    out.meanErosionM = spRes.meanErosionM;
    for (int i = 0; i < nVerts; ++i)
      out.flowMask[i] = std::max(out.flowMask[i], spRes.erosionMask[i]);
  }
  if (swSteps > 0)
  {
    Solvers::ShallowWaterParams swp{};
    swp.iterations = swSteps;
    swp.rainRate = params.swRain;
    const auto swRes = Solvers::SolveShallowWaterPDE(out.heights, stride, step, swp);
    out.heights = swRes.height;
    for (int i = 0; i < nVerts; ++i)
      out.waterMask[i] = std::max(out.waterMask[i], std::clamp(swRes.waterDepth[i] * 2.5, 0.0, 1.0));
  }

  Solvers::DrainageGraphParams dgp{};
  dgp.carveDepthM = wantRiverSim ? params.carveDepthM : 0.0;
  dgp.minOrder = (params.minOrder > 0) ? std::clamp(params.minOrder, 1, 5) : (wantConnected ? 3 : 2);
  dgp.valleySpreadM = std::clamp(step * 1.8, 45.0, 450.0);
  dgp.fillDepressions = true;
  out.drainage = Solvers::SolveDrainageGraph(out.heights, stride, x0, z0, step, dgp);
  if (wantRiverSim)
  {
    out.heights = out.drainage.height;
    for (int i = 0; i < nVerts; ++i)
      out.waterMask[i] = std::max(out.waterMask[i], std::max(out.drainage.riverMask[i], out.drainage.lakeMask[i]));
  }

  double minH = 1e9, maxH = -1e9, sumH = 0.0;
  for (double h : out.heights)
  {
    minH = std::min(minH, h);
    maxH = std::max(maxH, h);
    sumH += h;
  }
  std::vector<double> slopesDeg;
  slopesDeg.reserve(nVerts);
  int flatCnt = 0, cliffCnt = 0;
  double sumSlope = 0.0, maxSlope = 0.0;
  out.smoothNormals.assign(nVerts, Eigen::Vector3f(0.0f, 1.0f, 0.0f));
  for (int iz = 0; iz < stride; ++iz)
  {
    for (int ix = 0; ix < stride; ++ix)
    {
      const double hL = out.heights[iz * stride + std::max(0, ix - 1)];
      const double hR = out.heights[iz * stride + std::min(res, ix + 1)];
      const double hU = out.heights[std::max(0, iz - 1) * stride + ix];
      const double hD = out.heights[std::min(res, iz + 1) * stride + ix];
      const double dxs = (ix == 0 || ix == res) ? step : 2.0 * step;
      const double dzs = (iz == 0 || iz == res) ? step : 2.0 * step;
      const double gx = (hR - hL) / dxs;
      const double gz = (hD - hU) / dzs;
      const double sDeg = std::atan(std::hypot(gx, gz)) * (180.0 / std::numbers::pi);
      slopesDeg.push_back(sDeg);
      sumSlope += sDeg;
      maxSlope = std::max(maxSlope, sDeg);
      if (sDeg < 8.0)
        ++flatCnt;
      if (sDeg > 32.0)
        ++cliffCnt;
      Eigen::Vector3f n(static_cast<float>(-gx), 1.0f, static_cast<float>(-gz));
      const float nl = n.norm();
      out.smoothNormals[iz * stride + ix] = (nl > 1e-6f) ? (n / nl) : Eigen::Vector3f(0.0f, 1.0f, 0.0f);
    }
  }
  std::sort(slopesDeg.begin(), slopesDeg.end());
  out.minH = minH;
  out.maxH = maxH;
  out.meanH = sumH / std::max(1, nVerts);
  out.maxSlopeDeg = maxSlope;
  out.meanSlopeDeg = sumSlope / std::max(1, nVerts);
  out.p90SlopeDeg = slopesDeg.empty() ? 0.0 : slopesDeg[static_cast<size_t>(slopesDeg.size() * 0.90)];
  out.flatPct = 100.0 * static_cast<double>(flatCnt) / std::max(1, nVerts);
  out.cliffPct = 100.0 * static_cast<double>(cliffCnt) / std::max(1, nVerts);

  auto sampleH = [&](double wx, double wz) -> float
  {
    const double fx = std::clamp((wx - x0) / step, 0.0, static_cast<double>(res) - 1e-6);
    const double fz = std::clamp((wz - z0) / step, 0.0, static_cast<double>(res) - 1e-6);
    const int ix0 = static_cast<int>(std::floor(fx));
    const int iz0 = static_cast<int>(std::floor(fz));
    const double tx = fx - ix0, tz = fz - iz0;
    const double h00 = out.heights[iz0 * stride + ix0];
    const double h10 = out.heights[iz0 * stride + ix0 + 1];
    const double h01 = out.heights[(iz0 + 1) * stride + ix0];
    const double h11 = out.heights[(iz0 + 1) * stride + ix0 + 1];
    return static_cast<float>((h00 * (1.0 - tx) + h10 * tx) * (1.0 - tz) + (h01 * (1.0 - tx) + h11 * tx) * tz);
  };

  std::vector<int> polyCells;
  polyCells.push_back(safeOrigin);
  if (wantConnected)
  {
    for (int nb : grid.Neighbors(safeOrigin))
      polyCells.push_back(nb);
  }
  for (int cid : polyCells)
  {
    const auto cDir = grid.Center(cid).normalized();
    const auto refUp = std::abs(cDir.z()) < 0.9 ? Math::Vec(0, 0, 1) : Math::Vec(1, 0, 0);
    const auto east = refUp.cross(cDir).normalized();
    const auto north = cDir.cross(east).normalized();
    std::vector<Math::Vec> verts;
    auto pushUnique = [&](const Math::Vec& p)
    {
      const auto np = p.normalized();
      for (const auto& q : verts)
        if ((q - np).norm() < 1e-4)
          return;
      verts.push_back(np);
    };
    for (const auto& e : grid.Edges())
    {
      if (e.a == cid || e.b == cid)
      {
        pushUnique(e.start);
        pushUnique(e.end);
      }
    }
    std::sort(verts.begin(), verts.end(), [&](const Math::Vec& a, const Math::Vec& b) { return std::atan2(a.dot(north), a.dot(east)) < std::atan2(b.dot(north), b.dot(east)); });
    DrapedCellPolygon poly{};
    poly.cellId = cid;
    poly.isCenter = (cid == safeOrigin);
    if (wgPtr && cid >= 0 && cid < static_cast<int>(derived.cellLandformPrimary.size()))
    {
      const int lIdx = derived.cellLandformPrimary[cid];
      if (lIdx >= 0 && lIdx < static_cast<int>(wgPtr->landforms.size()))
        poly.landformId = wgPtr->landforms[lIdx].id;
    }
    const int kSub = 6;
    for (size_t vi = 0; vi < verts.size(); ++vi)
    {
      const auto& va = verts[vi];
      const auto& vb = verts[(vi + 1) % verts.size()];
      for (int s = 0; s < kSub; ++s)
      {
        const double frac = static_cast<double>(s) / static_cast<double>(kSub);
        const auto pSph = (va * (1.0 - frac) + vb * frac).normalized();
        double wx = 0.0, wz = 0.0;
        ProjectSphereToLocal(frame, pSph, wx, wz);
        if (std::abs(wx) <= effSpan * 0.52 && std::abs(wz) <= effSpan * 0.52)
          poly.points.emplace_back(static_cast<float>(wx - x0), sampleH(wx, wz) + static_cast<float>(std::max(4.0, effSpan * 0.0012)), static_cast<float>(wz - z0));
      }
    }
    out.cellPolygons.push_back(std::move(poly));
  }

  out.ok = true;
  return out;
}
} // namespace Derivia::WorldGen
