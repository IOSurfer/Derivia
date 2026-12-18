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
export const dot = (v: Vec, w: Vec) => v[0] * w[0] + v[1] * w[1] + v[2] * w[2];
export const sum = (v: Vec) => v[0] + v[1] + v[2];
export function add(a: Vec, b: Vec): Vec {
  return [a[0] + b[0], a[1] + b[1], a[2] + b[2]];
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
