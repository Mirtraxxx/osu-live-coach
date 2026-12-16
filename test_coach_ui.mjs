import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import vm from "node:vm";
import { fileURLToPath } from "node:url";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const htmlPath = path.join(__dirname, "coach_ui.html");
const html = fs.readFileSync(htmlPath, "utf8");

assert.ok(html.length > 1000, "coach_ui.html must be non-empty");

// 1. Extract all <script> blocks and validate JS syntax with vm.Script
const scriptMatches = [...html.matchAll(/<script\b([^>]*)>([\s\S]*?)<\/script>/gi)];
assert.ok(scriptMatches.length >= 1, "Expected at least one <script> block in coach_ui.html");

for (let i = 0; i < scriptMatches.length; i++) {
  const attrs = scriptMatches[i][1] || "";
  const code = scriptMatches[i][2] || "";
  assert.ok(!/\bsrc\s*=/i.test(attrs), `Inline script #${i + 1} must not have external src attribute`);
  new vm.Script(code, { filename: `coach_ui.html#script-${i + 1}` });
}
console.log(`PASS: Validated JS syntax across ${scriptMatches.length} <script> block(s).`);

// 2. Verify zero external CDN <script src="http..."> or <link href="http..."> dependencies
const externalScriptRegex = /<script\b[^>]*\bsrc\s*=\s*["']https?:\/\//i;
const externalLinkRegex = /<link\b[^>]*\bhref\s*=\s*["']https?:\/\//i;
const externalCssUrlRegex = /url\(\s*["']?https?:\/\//i;
assert.ok(!externalScriptRegex.test(html), "coach_ui.html must not reference external http(s) scripts");
assert.ok(!externalLinkRegex.test(html), "coach_ui.html must not reference external http(s) stylesheets/links");
assert.ok(!externalCssUrlRegex.test(html), "coach_ui.html must not reference external http(s) CSS urls");
assert.ok(!/<img\b[^>]*\bsrc\s*=\s*["']https?:\/\//i.test(html), "coach_ui.html must not load external images");
assert.ok(!/https?:\/\//i.test(html), "All external service requests must stay behind the local backend");
assert.ok(!/osucollector\.com/i.test(html), "The browser UI must never contact osu!Collector directly");
console.log("PASS: Zero external CDN script/link/font dependencies.");

// 3. Verify every required API endpoint is wired up in coach_ui.html
const requiredEndpoints = [
  "/api/state",
  "/api/replay/",
  "/api/training",
  "/api/maps/search",
  "/api/practice/generate",
  "/api/practice/list",
  "/api/practice/cleanup",
  "/api/compare",
  "/api/replays/upload",
  "/api/rescan",
  "/api/collections/local",
  "/api/collections/${kind}?",
  "/api/collections/${encodeURIComponent(collectionId)}",
  "/api/collections/import",
  "/beatmaps?${params.toString()}"
];

for (const endpoint of requiredEndpoints) {
  assert.ok(
    html.includes(endpoint),
    `Missing required API endpoint wiring in coach_ui.html: ${endpoint}`
  );
}
console.log(`PASS: All ${requiredEndpoints.length} required API endpoints are wired.`);

assert.ok(html.includes('data-tab="collections"'), "Collections tab must be present in navigation");
assert.ok(html.includes('id="tab-collections"'), "Collections tab panel must be present");
assert.ok(html.includes('data-kind="popular"'), "Popular collection browsing must be available");
assert.ok(html.includes('data-kind="recent"'), "Recent collection browsing must be available");
assert.ok(html.includes('loadCommunityCollections("search")'), "Community collection search must be available");
assert.ok(html.includes("collection-add-btn"), "Community collection cards must expose one-click add/merge");
assert.ok(html.includes("collectionDetailAddBtn"), "Collection detail view must expose add/merge");
console.log("PASS: Community collections tab and one-click actions are wired.");

// 4. Verify all critical backend field names appear in the UI code
const requiredFields = [
  "recommended_maps",
  "same_map_pairs",
  "pro_replays",
  "available_ghosts",
  "cursor_dwell_median_ms",
  "tap_dwell_position_pct",
  "miss_class",
  "obj_x",
  "obj_y",
  "taps_window",
  "choke_clusters",
  "rolling_drunkdeer",
  "beatmapCount",
  "nextPageCursor",
  "hasMore",
  "collection_id",
  "skipped_duplicates",
  "owned_locally"
];

const allScriptsText = scriptMatches.map((m) => m[2]).join("\n");
for (const field of requiredFields) {
  assert.ok(
    allScriptsText.includes(field),
    `Missing critical backend field binding in JS: ${field}`
  );
}
console.log(`PASS: All ${requiredFields.length} critical backend field bindings verified.`);
