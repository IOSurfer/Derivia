import { build } from "esbuild";
import { readFileSync, writeFileSync, mkdirSync, existsSync } from "node:fs";
import { basename, dirname, join } from "node:path";
const read = (p) => readFileSync(p, "utf8");
const result = await build({
  entryPoints: ["src/main.ts"],
  write: false,
  bundle: true,
  minify: true,
  metafile: true,
  target: "es2022",
});
const deps = new Set(
  Object.keys(result.metafile.inputs)
    .filter((x) => x.startsWith("node_modules/"))
    .map((x) => x.split("/")[1]),
);
const licenses = Array.from(deps, (name) => {
  const file = ["LICENSE", "LICENSE.txt", "LICENSE.md", "LICENSE-MIT"]
    .map((n) => "node_modules/" + name + "/" + n)
    .find(existsSync);
  if (!file) throw Error("Missing license for " + name);
  return name + "\n" + read(file);
}).join("\n");
const html = read("index.html")
  .replace("/*CSS*/", () => read("style.css"))
  .replace("/*JS*/", () =>
    result.outputFiles[0].text.replace(/<\/script/gi, "<\\/script"),
  )
  .replace(
    "</body>",
    () =>
      '<script type="text/plain" id="licenses">' +
      licenses.replace(/<\/script/gi, "<\\/script") +
      "</script></body>",
  );
const dist = "../../build/Atlas";
mkdirSync(dist, { recursive: true });
writeFileSync(join(dist, "index.html"), html);
console.log("Built " + dist + "/index.html");
if (process.argv[2]) {
  const path = process.argv[2];
  const data = JSON.parse(read(path));
  if (!["derivia.crust.v2", "derivia.crust.v3"].includes(data.format))
    throw Error("Expected a v2 or v3 crust snapshot");
  const target = join(dirname(path), basename(path, ".json") + ".atlas.html");
  writeFileSync(
    target,
    html.replace(
      />\s*null\s*<\/script>/,
      () => ">" + JSON.stringify(data).replaceAll("<", "\\u003c") + "</script>",
    ),
  );
  console.log("Embedded snapshot in " + target);
}
