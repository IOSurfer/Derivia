export type Vec = [number, number, number];
export const stacks = ["crust", "mantle", "melt", "fluid"] as const;
export type Stack = (typeof stacks)[number];
export type Material = { kg: Vec; elements_kg?: number[] };
export type Layer = Material & {
  sourceParcel?: number;
  origin: number;
  time_myr: number;
};
export type Parcel = Record<Stack, Layer[]> & {
  plate: number;
  normal: Vec;
  field_nT: Vec;
};
export type Movement = Material & {
  id: number;
  parent: number;
  from: number;
  to: number;
  source: Stack;
  destination: Stack;
  time_myr: number;
  source_myr: number;
  process: string;
  target_cell?: number;
  speed_cm_yr: number;
};
export interface Snapshot {
  format: string;
  elapsed_myr: number;
  configuration: {
    rings?: number;
    mesh_level?: number;
    radius_km: number;
    seed: number;
    step_myr: number;
    steps: number;
  };
  mesh?: {
    type: string;
    overlaps?: [number, number, number][][];
    centers: Vec[];
    solid_angles: number[];
    edges: [number, number, Vec, Vec][];
  };
  omega_rad_myr: Vec[];
  element_order: string[];
  elements: Record<
    string,
    {
      fractions: Vec;
      known: Vec;
      initial_kg: number;
      final_kg: number;
      coverage: number;
    }
  >;
  parcels: Parcel[];
  events: Movement[];
}
export type LocalStratum = {
  layer: Layer;
  parcel: number;
  plate: number;
  thicknessKm: number;
  topDepthKm: number;
  bottomDepthKm: number;
};
export type LocalSubcell = {
  eastIndex: number;
  northIndex: number;
  eastKm: number;
  northKm: number;
  polygonKm: [number, number][];
  areaM2: number;
  dominantParcel: number;
  dominantPlate: number;
  plateBoundary: boolean;
  thicknessKm: number;
  surfaceKm: number;
  parcel: Parcel;
  strata: LocalStratum[];
};
export type LocalCellView = {
  cell: number;
  resolution: number;
  areaM2: number;
  minSurfaceKm: number;
  maxSurfaceKm: number;
  subcells: LocalSubcell[];
};
export const dot = (v: Vec, w: Vec) => v[0] * w[0] + v[1] * w[1] + v[2] * w[2];
export const sum = (v: Vec) => v[0] + v[1] + v[2];
export function add(a: Vec, b: Vec): Vec {
  return [a[0] + b[0], a[1] + b[1], a[2] + b[2]];
}
function cross(a: Vec, b: Vec): Vec {
  return [
    a[1] * b[2] - a[2] * b[1],
    a[2] * b[0] - a[0] * b[2],
    a[0] * b[1] - a[1] * b[0],
  ];
}
function normalize(v: Vec): Vec {
  const len = Math.hypot(...v);
  return len > 0 ? [v[0] / len, v[1] / len, v[2] / len] : [0, 0, 0];
}
function localFrame(direction: Vec) {
  const up = normalize(direction);
  const rawEast: Vec = [-up[1], up[0], 0];
  const east =
    Math.hypot(...rawEast) > 1e-12 ? normalize(rawEast) : ([0, 1, 0] as Vec);
  const north = normalize(cross(up, east));
  return { east, north, up };
}
function tangentOffset(
  frame: { east: Vec; north: Vec; up: Vec },
  direction: Vec,
  scale = 1,
): [number, number] {
  const denom = dot(direction, frame.up);
  return [
    (scale * dot(direction, frame.east)) / denom,
    (scale * dot(direction, frame.north)) / denom,
  ];
}
function deduplicate(poly: Vec[]) {
  const out: Vec[] = [];
  for (const v of poly) {
    const prev = out.at(-1);
    if (
      !prev ||
      (v[0] - prev[0]) ** 2 + (v[1] - prev[1]) ** 2 + (v[2] - prev[2]) ** 2 >
        1e-24
    )
      out.push(v);
  }
  while (out.length >= 2) {
    const a = out[0],
      b = out.at(-1)!;
    if ((a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2 + (a[2] - b[2]) ** 2 > 1e-24)
      break;
    out.pop();
  }
  return out;
}
function clipPolygon(poly: Vec[], normal: Vec) {
  if (!poly.length) return [];
  const out: Vec[] = [];
  let a = poly.at(-1)!;
  let x = dot(a, normal);
  for (const b of poly) {
    const y = dot(b, normal);
    if ((x < 0 && y > 0) || (x > 0 && y < 0)) {
      const s = Math.abs(y),
        t = Math.abs(x);
      out.push(
        normalize([
          s * a[0] + t * b[0],
          s * a[1] + t * b[1],
          s * a[2] + t * b[2],
        ]),
      );
    }
    if (y >= 0) out.push(b);
    a = b;
    x = y;
  }
  return deduplicate(out);
}
function triangleArea(a: Vec, b: Vec, c: Vec) {
  const ab: Vec = [b[0] - a[0], b[1] - a[1], b[2] - a[2]];
  const ac: Vec = [c[0] - a[0], c[1] - a[1], c[2] - a[2]];
  return (
    2 *
    Math.atan2(
      Math.abs(dot(a, cross(ab, ac))),
      1 + dot(a, b) + dot(b, c) + dot(c, a),
    )
  );
}
function polygonArea(poly: Vec[]) {
  let area = 0;
  for (let i = 2; i < poly.length; i++)
    area += triangleArea(poly[0], poly[i - 1], poly[i]);
  return area;
}
function polygonCentroid(poly: Vec[]) {
  let accum: Vec = [0, 0, 0];
  for (let i = 2; i < poly.length; i++) {
    const w = triangleArea(poly[0], poly[i - 1], poly[i]);
    const tri = normalize(add(add(poly[0], poly[i - 1]), poly[i]));
    accum = [
      accum[0] + w * tri[0],
      accum[1] + w * tri[1],
      accum[2] + w * tri[2],
    ];
  }
  if (dot(accum, accum) <= 1e-30) for (const v of poly) accum = add(accum, v);
  return normalize(accum);
}
export function center(id: number, rings: number): Vec {
  const width = 2 * rings,
    z = 1 - (2 * (Math.floor(id / width) + 0.5)) / rings,
    r = Math.sqrt(1 - z * z),
    lon = 2 * Math.PI * (((id % width) + 0.5) / width - 0.5);
  return [r * Math.cos(lon), r * Math.sin(lon), z];
}
function rotate(p: Vec, omega: Vec, dt: number): Vec {
  const speed = Math.hypot(...omega);
  if (speed === 0) return p;
  const [x, y, z] = omega,
    c = Math.cos(dt * speed),
    s = Math.sin(dt * speed) / speed,
    t = (dot(omega, p) * (1 - c)) / (speed * speed);
  return [
    p[0] * c + (y * p[2] - z * p[1]) * s + x * t,
    p[1] * c + (z * p[0] - x * p[2]) * s + y * t,
    p[2] * c + (x * p[1] - y * p[0]) * s + z * t,
  ];
}
export function coordinates([x, y, z]: Vec): [number, number] {
  return [
    (Math.atan2(y, x) * 180) / Math.PI,
    (Math.atan2(z, Math.hypot(x, y)) * 180) / Math.PI,
  ];
}
function valid(condition: unknown, reason: string): asserts condition {
  if (!condition) throw Error(reason);
}
const vector = (v: number[], n = 3) =>
  Array.isArray(v) && v.length === n && v.every(Number.isFinite);
export class Run {
  data: Snapshot;
  areas: number[];
  byId = new Map<number, Movement>();
  activity: Movement[][];
  byStep: Movement[][];
  constructor(data: Snapshot) {
    valid(
      data?.format === "derivia.crust.v2" ||
        data?.format === "derivia.crust.v3",
      "Open a v2 or v3 crust snapshot from DeriviaSim.",
    );
    const { rings, steps, step_myr, radius_km } = data.configuration;
    const count = data.parcels.length;
    const scale = (radius_km * 1000) ** 2;
    if (data.format === "derivia.crust.v2") {
      valid(
        !data.mesh &&
          rings !== undefined &&
          Number.isInteger(rings) &&
          rings >= 2 &&
          rings <= 256 &&
          count === 2 * rings * rings,
        "Invalid ring grid.",
      );
      this.areas = Array(count).fill((4 * Math.PI * scale) / count);
    } else {
      const level = data.configuration.mesh_level,
        mesh = data.mesh;
      const unit = (p: Vec) => vector(p) && Math.abs(dot(p, p) - 1) < 1e-10;
      valid(
        mesh?.type === "icosphere-voronoi" &&
          level !== undefined &&
          Number.isInteger(level) &&
          level >= 0 &&
          level <= 7 &&
          count === 10 * 4 ** level + 2 &&
          mesh.centers.length === count &&
          mesh.centers.every(unit) &&
          vector(mesh.solid_angles, count) &&
          mesh.solid_angles.every((x) => x > 0) &&
          Math.abs(mesh.solid_angles.reduce((a, b) => a + b, 0) - 4 * Math.PI) <
            1e-9 &&
          mesh.edges.length === 3 * count - 6,
        "Invalid spherical mesh.",
      );
      const seen = new Set<number>();
      const degree = new Uint8Array(count);
      for (const [a, b, u, v] of mesh.edges) {
        const key = a * count + b;
        valid(
          Number.isInteger(a) &&
            Number.isInteger(b) &&
            a >= 0 &&
            a < b &&
            b < count &&
            !seen.has(key) &&
            unit(u) &&
            unit(v) &&
            dot(u, v) < 1 &&
            ++degree[a] <= 6 &&
            ++degree[b] <= 6,
          "Invalid shared edge.",
        );
        seen.add(key);
      }
      valid(
        degree.every((n) => n >= 5),
        "Incomplete cell boundary.",
      );
      if (mesh.overlaps !== undefined) {
        valid(
          Array.isArray(mesh.overlaps) && mesh.overlaps.length === count,
          "Invalid overlap count.",
        );
        const sums = new Float64Array(count),
          areas = new Float64Array(count);
        mesh.overlaps.forEach((row, i) => {
          let area = 0;
          const sources = new Set<number>();
          for (const [j, a, w] of row) {
            valid(
              Number.isInteger(j) &&
                j >= 0 &&
                j < count &&
                !sources.has(j) &&
                Number.isFinite(a) &&
                a > 0 &&
                Number.isFinite(w) &&
                w > 0 &&
                w <= 1,
              "Invalid overlap.",
            );
            sources.add(j);
            area += a;
            sums[j] += w;
            areas[j] += a;
          }
          valid(
            Math.abs(area / mesh.solid_angles[i] - 1) < 1e-9,
            "Incomplete cell coverage.",
          );
        });
        valid(
          sums.every((x) => Math.abs(x - 1) < 1e-10) &&
            mesh.overlaps.every((row) =>
              row.every(([j, a, w]) => Math.abs(w - a / areas[j]) < 1e-12),
            ),
          "Nonconservative weights.",
        );
      }
      this.areas = mesh.solid_angles.map((x) => x * scale);
    }
    valid(
      Number.isInteger(steps) &&
        steps >= 0 &&
        steps <= 10000 &&
        step_myr > 0 &&
        Number.isFinite(step_myr) &&
        Number.isFinite(radius_km) &&
        radius_km > 0 &&
        Math.abs(data.elapsed_myr - steps * step_myr) < 1e-6,
      "Invalid grid or clock.",
    );
    this.data = data;

    this.activity = Array.from({ length: count }, () => []);
    this.byStep = Array.from({ length: steps + 1 }, () => []);
    const names = data.element_order;
    valid(
      names.length > 0 &&
        new Set(names).size === names.length &&
        names.every(
          (n) =>
            /^[A-Z][a-z]?$/.test(n) &&
            vector(data.elements[n]?.fractions) &&
            vector(data.elements[n]?.known),
        ),
      "Invalid element table.",
    );
    for (const name of names) {
      const entry = data.elements[name];
      valid(
        [entry.initial_kg, entry.final_kg, entry.coverage].every(
          (v) => Number.isFinite(v) && v >= 0,
        ) && entry.coverage <= 1.00000001,
        "Invalid elemental budget.",
      );
    }
    const check = (m: Material) =>
      valid(
        vector(m.kg) &&
          m.kg.every((v) => v >= 0) &&
          (!m.elements_kg ||
            (vector(m.elements_kg, names.length) &&
              m.elements_kg.every((v) => v >= 0))),
        "Invalid layer inventory.",
      );
    const origins = new Map<number, string>();
    const register = (id: number, loc: string) => {
      valid(
        Number.isSafeInteger(id) &&
          id > 0 &&
          (!origins.has(id) || origins.get(id) === loc),
        "Inconsistent layer origin.",
      );
      origins.set(id, loc);
    };
    data.parcels.forEach((p, i) => {
      valid(
        Number.isInteger(p.plate) &&
          p.plate >= 0 &&
          vector(data.omega_rad_myr[p.plate]) &&
          vector(p.normal) &&
          Math.abs(Math.hypot(...p.normal) - 1) < 1e-6 &&
          vector(p.field_nT),
        "Invalid parcel geometry.",
      );
      for (const r of stacks)
        for (const l of p[r]) {
          check(l);
          valid(
            l.time_myr >= 0 &&
              l.time_myr <= data.elapsed_myr &&
              !origins.has(l.origin),
            "Invalid layer age or duplicate ID.",
          );
          register(l.origin, [i, r, l.time_myr].join("/"));
        }
    });
    let last = 0;
    for (const e of data.events) {
      check(e);
      const step = Math.round(e.time_myr / step_myr);
      valid(
        typeof e.process === "string" &&
          Number.isFinite(e.speed_cm_yr) &&
          Number.isSafeInteger(e.id) &&
          e.id > last &&
          Number.isSafeInteger(e.parent) &&
          e.parent >= 0 &&
          e.parent < e.id &&
          step >= 1 &&
          step <= steps &&
          Math.abs(step * step_myr - e.time_myr) < 1e-6 &&
          [e.from, e.to].every(
            (i) => Number.isInteger(i) && i >= 0 && i < count,
          ) &&
          stacks.includes(e.source) &&
          stacks.includes(e.destination) &&
          /^[a-z_]+$/.test(e.process),
        "Inconsistent event history.",
      );
      if (e.parent) {
        valid(
          e.source_myr >= 0 &&
            e.source_myr < e.time_myr &&
            (!e.source_myr || this.byId.has(e.parent)),
          "Missing parent event.",
        );
        register(e.parent, [e.from, e.source, e.source_myr].join("/"));
        register(e.id, [e.to, e.destination, e.time_myr].join("/"));
      } else
        valid(
          sum(e.kg) === 0 &&
            (e.process === "transform" ||
              (e.process === "relocation" &&
                Number.isInteger(e.target_cell) &&
                e.target_cell! >= 0 &&
                e.target_cell! < count)),
          "Invalid geometry event.",
        );
      last = e.id;
      this.byId.set(e.id, e);
      this.byStep[step].push(e);
      this.activity[e.from].push(e);
      if (e.from !== e.to) this.activity[e.to].push(e);
    }
    for (const p of data.parcels)
      for (const r of stacks)
        for (const l of p[r])
          valid(
            !l.time_myr || this.byId.get(l.origin)?.parent,
            "Missing deposit event.",
          );
  }
  amount(m: Material, index: number) {
    return (
      m.elements_kg?.[index] ??
      dot(m.kg, this.data.elements[this.data.element_order[index]].fractions)
    );
  }
  fixedFrame(): Parcel[] {
    const mesh = this.data.mesh;
    if (!mesh?.overlaps) throw Error("Missing final remap.");
    return mesh.overlaps.map((row, i) => {
      const dominant = row.reduce((a, b) => (b[1] > a[1] ? b : a))[0];
      const cell: Parcel = {
        ...this.data.parcels[dominant],
        normal: mesh.centers[i],
        crust: [],
        mantle: [],
        melt: [],
        fluid: [],
      };
      for (const key of stacks) {
        for (const [sourceParcel, , w] of row) {
          for (const l of this.data.parcels[sourceParcel][key])
            cell[key].push({
              ...l,
              sourceParcel,
              kg: l.kg.map((x) => x * w) as Vec,
              elements_kg: l.elements_kg?.map((x) => x * w),
            });
        }
        cell[key].sort((a, b) => a.origin - b.origin);
      }
      return cell;
    });
  }
  subdivideCell(cell: number, resolution = 4): LocalCellView {
    const mesh = this.data.mesh;
    if (!mesh?.overlaps) throw Error("Missing final remap.");
    valid(
      Number.isInteger(cell) && cell >= 0 && cell < this.data.parcels.length,
      "Invalid cell index.",
    );
    valid(
      Number.isInteger(resolution) && resolution >= 1 && resolution <= 32,
      "Invalid subcell resolution.",
    );
    const frame = localFrame(mesh.centers[cell]);
    const vertices: Vec[] = [];
    for (const [a, b, u, v] of mesh.edges) {
      if (a === cell || b === cell) {
        vertices.push(u, v);
      }
    }
    vertices.sort(
      (p, q) =>
        Math.atan2(dot(frame.north, p), dot(frame.east, p)) -
        Math.atan2(dot(frame.north, q), dot(frame.east, q)),
    );
    const boundary = deduplicate(vertices);
    valid(boundary.length >= 3, "Invalid cell polygon.");
    const pts = boundary.map((v) => tangentOffset(frame, v, 1));
    const minX = Math.min(...pts.map((p) => p[0])),
      maxX = Math.max(...pts.map((p) => p[0])),
      minY = Math.min(...pts.map((p) => p[1])),
      maxY = Math.max(...pts.map((p) => p[1]));
    const cellSolid = mesh.solid_angles[cell];
    const tiles: {
      eastIndex: number;
      northIndex: number;
      center: Vec;
      solidAngle: number;
      boundary: Vec[];
    }[] = [];
    for (let northIndex = 0; northIndex < resolution; northIndex++) {
      const y0 = minY + ((maxY - minY) * northIndex) / resolution,
        y1 = minY + ((maxY - minY) * (northIndex + 1)) / resolution;
      for (let eastIndex = 0; eastIndex < resolution; eastIndex++) {
        let tile = boundary;
        if (resolution > 1) {
          const x0 = minX + ((maxX - minX) * eastIndex) / resolution,
            x1 = minX + ((maxX - minX) * (eastIndex + 1)) / resolution;
          tile = clipPolygon(tile, [
            frame.east[0] - x0 * frame.up[0],
            frame.east[1] - x0 * frame.up[1],
            frame.east[2] - x0 * frame.up[2],
          ]);
          if (tile.length < 3) continue;
          tile = clipPolygon(tile, [
            x1 * frame.up[0] - frame.east[0],
            x1 * frame.up[1] - frame.east[1],
            x1 * frame.up[2] - frame.east[2],
          ]);
          if (tile.length < 3) continue;
          tile = clipPolygon(tile, [
            frame.north[0] - y0 * frame.up[0],
            frame.north[1] - y0 * frame.up[1],
            frame.north[2] - y0 * frame.up[2],
          ]);
          if (tile.length < 3) continue;
          tile = clipPolygon(tile, [
            y1 * frame.up[0] - frame.north[0],
            y1 * frame.up[1] - frame.north[1],
            y1 * frame.up[2] - frame.north[2],
          ]);
          if (tile.length < 3) continue;
        }
        const solidAngle = polygonArea(tile);
        if (solidAngle <= cellSolid * 1e-13) continue;
        tiles.push({
          eastIndex,
          northIndex,
          center: polygonCentroid(tile),
          solidAngle,
          boundary: tile,
        });
      }
    }
    const row = mesh.overlaps[cell];
    const rawAreas = tiles.map(() => new Float64Array(row.length));
    const sourceSums = new Float64Array(row.length);
    for (let m = 0; m < row.length; m++) {
      const j = row[m][0];
      const pj = this.data.parcels[j].normal;
      let bestQ = 0,
        bestArea = -1;
      for (let q = 0; q < tiles.length; q++) {
        let piece = tiles[q].boundary,
          copies = 1;
        for (let other = 0; other < row.length; other++) {
          const k = row[other][0];
          if (j === k) continue;
          const pk = this.data.parcels[k].normal;
          const n: Vec = [pj[0] - pk[0], pj[1] - pk[1], pj[2] - pk[2]];
          if (n[0] === 0 && n[1] === 0 && n[2] === 0) {
            copies++;
            continue;
          }
          piece = clipPolygon(piece, n);
          if (piece.length < 3) break;
        }
        const a = piece.length >= 3 ? polygonArea(piece) / copies : 0;
        if (a > bestArea) {
          bestArea = a;
          bestQ = q;
        }
        if (a > tiles[q].solidAngle * 1e-13) {
          rawAreas[q][m] = a;
          sourceSums[m] += a;
        }
      }
      if (!(sourceSums[m] > 0) && bestArea > 0) {
        rawAreas[bestQ][m] = bestArea;
        sourceSums[m] = bestArea;
      }
    }
    const radiusKm = this.data.configuration.radius_km;
    const scale = (radiusKm * 1000) ** 2;
    let minSurfaceKm = Infinity,
      maxSurfaceKm = -Infinity;
    const subcells: LocalSubcell[] = tiles.map((tile, q) => {
      const overlaps: { parcel: number; area: number; weight: number }[] = [];
      for (let m = 0; m < row.length; m++) {
        const a = rawAreas[q][m];
        if (a > 0)
          overlaps.push({
            parcel: row[m][0],
            area: a,
            weight: row[m][2] * (a / sourceSums[m]),
          });
      }
      const dominant = overlaps.reduce((best, cur) =>
        cur.area > best.area ||
        (cur.area === best.area && cur.parcel < best.parcel)
          ? cur
          : best,
      );
      const dominantParcel = dominant.parcel;
      const dominantPlate = this.data.parcels[dominantParcel].plate;
      const plateBoundary =
        new Set(overlaps.map((ov) => this.data.parcels[ov.parcel].plate)).size >
        1;
      const parcel: Parcel = {
        ...this.data.parcels[dominantParcel],
        normal: tile.center,
        crust: [],
        mantle: [],
        melt: [],
        fluid: [],
      };
      const rawStrata: { layer: Layer; parcel: number; plate: number }[] = [];
      for (const key of stacks) {
        for (const ov of overlaps) {
          const src = this.data.parcels[ov.parcel];
          for (const l of src[key]) {
            const scaled: Layer = {
              ...l,
              sourceParcel: ov.parcel,
              kg: l.kg.map((x) => x * ov.weight) as Vec,
              elements_kg: l.elements_kg?.map((x) => x * ov.weight),
            };
            parcel[key].push(scaled);
            if (key === "crust")
              rawStrata.push({
                layer: scaled,
                parcel: ov.parcel,
                plate: src.plate,
              });
          }
        }
        parcel[key].sort((a, b) => a.origin - b.origin);
      }
      rawStrata.sort((a, b) =>
        a.layer.origin !== b.layer.origin
          ? a.layer.origin - b.layer.origin
          : a.parcel - b.parcel,
      );
      const areaM2 = tile.solidAngle * scale;
      let depthKm = 0;
      const strata: LocalStratum[] = rawStrata.map((s) => ({
        ...s,
        thicknessKm:
          dot(s.layer.kg, [1 / 2700, 1 / 2900, 1 / 3000]) / areaM2 / 1000,
        topDepthKm: 0,
        bottomDepthKm: 0,
      }));
      for (let i = strata.length - 1; i >= 0; i--) {
        strata[i].topDepthKm = depthKm;
        depthKm += strata[i].thicknessKm;
        strata[i].bottomDepthKm = depthKm;
      }
      const surfaceKm = depthKm - 12;
      minSurfaceKm = Math.min(minSurfaceKm, surfaceKm);
      maxSurfaceKm = Math.max(maxSurfaceKm, surfaceKm);
      const [eastKm, northKm] = tangentOffset(frame, tile.center, radiusKm);
      return {
        eastIndex: tile.eastIndex,
        northIndex: tile.northIndex,
        eastKm,
        northKm,
        polygonKm: tile.boundary.map((v) => tangentOffset(frame, v, radiusKm)),
        areaM2,
        dominantParcel,
        dominantPlate,
        plateBoundary,
        thicknessKm: depthKm,
        surfaceKm,
        parcel,
        strata,
      };
    });
    return {
      cell,
      resolution,
      areaM2: this.areas[cell],
      minSurfaceKm,
      maxSurfaceKm,
      subcells,
    };
  }
  trace(id: number) {
    const chain: Movement[] = [];
    while (this.byId.has(id)) {
      const event = this.byId.get(id)!;
      chain.push(event);
      id = event.parent;
    }
    return chain;
  }
  /// Reconstruct a layer from its surviving mass plus every withdrawal after the requested time.
  frame(step: number): Parcel[] {
    const { steps, step_myr, rings } = this.data.configuration;
    valid(
      Number.isInteger(step) && step >= 0 && step <= steps,
      "Invalid step.",
    );
    if (step === steps) return this.data.parcels;
    const exists = (time: number) => Math.round(time / step_myr) <= step;
    const result = this.data.parcels.map((p, i) => {
      const relocation = this.activity[i].findLast(
        (e) => e.process === "relocation" && exists(e.time_myr),
      );
      const cell = relocation?.target_cell ?? i;
      const start = this.data.mesh?.centers[cell] ?? center(cell, rings!);
      const normal = rotate(
        start,
        this.data.omega_rad_myr[p.plate],
        step * step_myr - (relocation?.time_myr ?? 0),
      );
      return {
        ...p,
        normal,
        crust: [],
        mantle: [],
        melt: [],
        fluid: [],
      } as Parcel;
    });
    const layers = new Map<number, Layer>();
    const restore = (
      i: number,
      r: Stack,
      id: number,
      t: number,
      m: Material,
    ) => {
      if (!exists(t)) return;
      let l = layers.get(id);
      if (!l) {
        l = { origin: id, time_myr: t, kg: m.kg, elements_kg: m.elements_kg };
        result[i][r].push(l);
        layers.set(id, l);
      } else {
        if (l.elements_kg || m.elements_kg)
          l.elements_kg = this.data.element_order.map(
            (_, index) => this.amount(l!, index) + this.amount(m, index),
          );
        l.kg = add(l.kg, m.kg);
      }
    };
    this.data.parcels.forEach((p, i) => {
      for (const r of stacks)
        for (const l of p[r]) restore(i, r, l.origin, l.time_myr, l);
    });
    for (let j = step + 1; j <= steps; j++)
      for (const e of this.byStep[j])
        if (e.parent) restore(e.from, e.source, e.parent, e.source_myr, e);
    for (const p of result)
      for (const r of stacks) p[r].sort((a, b) => a.origin - b.origin);
    return result;
  }
}
