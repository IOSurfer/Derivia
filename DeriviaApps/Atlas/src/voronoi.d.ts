declare module "d3-geo-voronoi" {
  export function geoVoronoi(points: [number, number][]): {
    polygons(): GeoJSON.FeatureCollection<GeoJSON.Polygon>;
    find(x: number, y: number): number;
  };
}
