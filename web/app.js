const SAMPLE_AST = {
  kind: "Program", label: "TranslationUnit", line: 1, col: 1,
  children: [
    {
      kind: "FunctionDecl", label: "int factorial(int n)", line: 3, col: 5,
      children: [
        { kind: "Param", label: "int n", line: 3, col: 19 },
        {
          kind: "IfStmt", label: "if", line: 4, col: 5,
          children: [
            {
              kind: "BinaryExpr", label: "<=", line: 4, col: 11,
              children: [
                { kind: "VarExpr", label: "n", line: 4, col: 9 },
                { kind: "IntLit", label: "1", line: 4, col: 14 }
              ]
            },
            {
              kind: "BlockStmt", label: "{...}", line: 4, col: 17,
              children: [
                {
                  kind: "ReturnStmt", label: "return", line: 5, col: 9,
                  children: [{ kind: "IntLit", label: "1", line: 5, col: 16 }]
                }
              ]
            }
          ]
        },
        {
          kind: "ReturnStmt", label: "return", line: 7, col: 5,
          children: [
            {
              kind: "BinaryExpr", label: "*", line: 7, col: 14,
              children: [
                { kind: "VarExpr", label: "n", line: 7, col: 12 },
                {
                  kind: "CallExpr", label: "factorial()", line: 7, col: 16,
                  children: [
                    {
                      kind: "BinaryExpr", label: "-", line: 7, col: 28,
                      children: [
                        { kind: "VarExpr", label: "n", line: 7, col: 26 },
                        { kind: "IntLit", label: "1", line: 7, col: 30 }
                      ]
                    }
                  ]
                }
              ]
            }
          ]
        }
      ]
    },
    {
      kind: "FunctionDecl", label: "int main()", line: 10, col: 5,
      children: [
        {
          kind: "VarDeclStmt", label: "int sum", line: 11, col: 5,
          children: [
            {
              kind: "BinaryExpr", label: "+", line: 11, col: 17,
              children: [
                { kind: "IntLit", label: "2", line: 11, col: 15 },
                {
                  kind: "BinaryExpr", label: "*", line: 11, col: 21,
                  children: [
                    { kind: "IntLit", label: "3", line: 11, col: 19 },
                    { kind: "IntLit", label: "4", line: 11, col: 23 }
                  ]
                }
              ]
            }
          ]
        },
        {
          kind: "ForStmt", label: "for", line: 12, col: 5,
          children: [
            {
              kind: "VarDeclStmt", label: "int i", line: 12, col: 10,
              children: [{ kind: "IntLit", label: "1", line: 12, col: 18 }]
            },
            {
              kind: "BinaryExpr", label: "<=", line: 12, col: 23,
              children: [
                { kind: "VarExpr", label: "i", line: 12, col: 21 },
                { kind: "IntLit", label: "5", line: 12, col: 26 }
              ]
            },
            { kind: "UnaryExpr", label: "i++", line: 12, col: 29 },
            {
              kind: "BlockStmt", label: "{...}", line: 12, col: 34,
              children: [
                {
                  kind: "ExprStmt", label: "expr", line: 13, col: 9,
                  children: [
                    {
                      kind: "AssignExpr", label: "sum =", line: 13, col: 13,
                      children: [
                        {
                          kind: "BinaryExpr", label: "+", line: 13, col: 13,
                          children: [
                            { kind: "VarExpr", label: "sum", line: 13, col: 9 },
                            {
                              kind: "CallExpr", label: "factorial()", line: 13, col: 16,
                              children: [{ kind: "VarExpr", label: "i", line: 13, col: 26 }]
                            }
                          ]
                        }
                      ]
                    }
                  ]
                }
              ]
            }
          ]
        },
        {
          kind: "ExprStmt", label: "expr", line: 15, col: 5,
          children: [
            {
              kind: "CallExpr", label: "printf()", line: 15, col: 5,
              children: [
                { kind: "StrLit", label: "\"result = %d\\n\"", line: 15, col: 12 },
                { kind: "VarExpr", label: "sum", line: 15, col: 29 }
              ]
            }
          ]
        },
        {
          kind: "ReturnStmt", label: "return", line: 16, col: 5,
          children: [{ kind: "IntLit", label: "0", line: 16, col: 12 }]
        }
      ]
    }
  ]
};

const NODE_W = 152;
const NODE_H = 44;

const DECL_KINDS = new Set(["Program", "FunctionDecl", "Param", "VarDeclStmt"]);
const STMT_KINDS = new Set(["BlockStmt", "IfStmt", "WhileStmt", "ForStmt", "ReturnStmt", "ExprStmt"]);
const EXPR_KINDS = new Set(["BinaryExpr", "UnaryExpr", "AssignExpr", "CallExpr"]);

function nodeCategory(kind) {
  if (DECL_KINDS.has(kind)) return "decl";
  if (STMT_KINDS.has(kind)) return "stmt";
  if (EXPR_KINDS.has(kind)) return "expr";
  return "lit";
}

function truncate(str, maxLen) {
  const s = String(str ?? "");
  return s.length > maxLen ? `${s.slice(0, maxLen - 1)}…` : s;
}

const svg = d3.select("#tree-svg");
const gRoot = svg.append("g");
const gLinks = gRoot.append("g");
const gNodes = gRoot.append("g");

const zoom = d3.zoom()
  .scaleExtent([0.15, 2.5])
  .on("zoom", (e) => gRoot.attr("transform", e.transform));
svg.call(zoom).on("dblclick.zoom", null);

const treeLayout = d3.tree().nodeSize([NODE_H + 18, NODE_W + 64]);
const linkShape = d3.linkHorizontal().x((d) => d.y).y((d) => d.x);

let root = null;
let selectedId = null;
let nodeSeq = 0;

function selectNode(d) {
  selectedId = d.id;
  gNodes.selectAll("g.node").classed("selected", (n) => n.id === selectedId);

  document.getElementById("ins-kind").textContent = d.data.kind || "Unknown";
  document.getElementById("ins-label").textContent = d.data.label ?? "—";
  document.getElementById("ins-loc").textContent =
    d.data.line != null ? `line ${d.data.line}, col ${d.data.col ?? 1}` : "—";
  document.getElementById("ins-path").textContent =
    d.ancestors().reverse().map((a) => a.data.kind).join(" › ");
}

function toggleFold(d) {
  if (d.children) {
    d._children = d.children;
    d.children = null;
  } else if (d._children) {
    d.children = d._children;
    d._children = null;
  } else {
    return;
  }
  renderTree(d, true);
}

function renderTree(source = root, animate = true) {
  if (!root) return;
  treeLayout(root);

  const duration = animate ? 180 : 0;
  const nodeSel = gNodes.selectAll("g.node").data(root.descendants(), (d) => d.id);

  const nodeEnter = nodeSel.enter()
    .append("g")
    .attr("class", (d) => `node ${nodeCategory(d.data.kind)}`)
    .attr("transform", () => `translate(${source.y},${source.x})`)
    .on("click", (e, d) => {
      e.stopPropagation();
      selectNode(d);
    })
    .on("dblclick", (e, d) => {
      e.stopPropagation();
      toggleFold(d);
    });

  nodeEnter.append("rect")
    .attr("class", "card")
    .attr("x", -NODE_W / 2)
    .attr("y", -NODE_H / 2)
    .attr("width", NODE_W)
    .attr("height", NODE_H);

  nodeEnter.append("text")
    .attr("class", "kind")
    .attr("x", -NODE_W / 2 + 10)
    .attr("y", -6)
    .text((d) => truncate(d.data.kind, 20));

  nodeEnter.append("text")
    .attr("class", "label")
    .attr("x", -NODE_W / 2 + 10)
    .attr("y", 12)
    .text((d) => truncate(d.data.label, 18));

  const badge = nodeEnter.append("g")
    .attr("class", "badge")
    .attr("transform", `translate(${NODE_W / 2 - 10}, 0)`)
    .on("click", (e, d) => {
      e.stopPropagation();
      toggleFold(d);
    });
  badge.append("rect").attr("width", 26).attr("height", 16).attr("y", -8);
  badge.append("text").attr("x", 13).attr("y", 0);

  const nodeMerge = nodeEnter.merge(nodeSel);
  nodeMerge.classed("selected", (d) => d.id === selectedId);
  nodeMerge.select("g.badge")
    .style("display", (d) => (d._children?.length ? null : "none"))
    .select("text")
    .text((d) => (d._children ? `+${d._children.length}` : ""));

  nodeMerge.transition()
    .duration(duration)
    .attr("transform", (d) => `translate(${d.y},${d.x})`);

  nodeSel.exit()
    .transition()
    .duration(duration)
    .style("opacity", 0)
    .attr("transform", () => `translate(${source.y},${source.x})`)
    .remove();

  const linkSel = gLinks.selectAll("path.link").data(root.links(), (d) => d.target.id);

  linkSel.enter()
    .append("path")
    .attr("class", "link")
    .attr("d", () => linkShape({ source, target: source }))
    .merge(linkSel)
    .transition()
    .duration(duration)
    .attr("d", (d) => linkShape({
      source: { x: d.source.x, y: d.source.y + NODE_W / 2 },
      target: { x: d.target.x, y: d.target.y - NODE_W / 2 }
    }));

  linkSel.exit().remove();
}

function fitView(animate = true) {
  if (!root) return;
  const wrap = document.getElementById("canvas-wrap");
  const w = wrap.clientWidth;
  const h = wrap.clientHeight;
  if (!w || !h) {
    requestAnimationFrame(() => fitView(false));
    return;
  }

  const nodes = root.descendants();
  const minX = Math.min(...nodes.map((d) => d.y)) - NODE_W / 2 - 40;
  const maxX = Math.max(...nodes.map((d) => d.y)) + NODE_W / 2 + 40;
  const minY = Math.min(...nodes.map((d) => d.x)) - NODE_H / 2 - 40;
  const maxY = Math.max(...nodes.map((d) => d.x)) + NODE_H / 2 + 40;

  const scale = Math.min(1.15, Math.max(0.2, Math.min(w / (maxX - minX), h / (maxY - minY)) * 0.92));
  const tx = w / 2 - ((minX + maxX) / 2) * scale;
  const ty = h / 2 - ((minY + maxY) / 2) * scale;
  const transform = d3.zoomIdentity.translate(tx, ty).scale(scale);

  if (animate) {
    svg.transition().duration(220).call(zoom.transform, transform);
  } else {
    svg.call(zoom.transform, transform);
  }
}

function loadAstData(data, name) {
  if (!data || typeof data !== "object" || !data.kind) {
    throw new Error("Expected AST JSON root object with 'kind' field.");
  }
  gLinks.selectAll("*").remove();
  gNodes.selectAll("*").remove();

  root = d3.hierarchy(data, (d) => d.children);
  root.each((d) => { d.id = ++nodeSeq; });

  document.getElementById("source-name").textContent = name;
  renderTree(root, false);
  selectNode(root);
  fitView(false);
}

async function loadJsonFile(file) {
  if (!file) return;
  try {
    loadAstData(JSON.parse(await file.text()), file.name);
  } catch (err) {
    alert(`Invalid AST JSON (${file.name}): ${err.message}`);
  }
}

document.getElementById("file-input").addEventListener("change", (e) => {
  loadJsonFile(e.target.files[0]);
  e.target.value = "";
});

document.getElementById("btn-expand").addEventListener("click", () => {
  if (!root) return;
  root.each((d) => {
    if (d._children) {
      d.children = d._children;
      d._children = null;
    }
  });
  renderTree(root, true);
  fitView(true);
});

document.getElementById("btn-collapse").addEventListener("click", () => {
  if (!root?.children) return;
  root.children.forEach((fn) => {
    fn.each((d) => {
      if (d !== fn && d.children) {
        d._children = d.children;
        d.children = null;
      }
    });
  });
  renderTree(root, true);
  fitView(true);
});

document.getElementById("btn-fit").addEventListener("click", () => fitView(true));

const wrap = document.getElementById("canvas-wrap");
wrap.addEventListener("dragover", (e) => {
  e.preventDefault();
  wrap.classList.add("dragover");
});
wrap.addEventListener("dragleave", (e) => {
  if (!wrap.contains(e.relatedTarget)) wrap.classList.remove("dragover");
});
wrap.addEventListener("drop", (e) => {
  e.preventDefault();
  wrap.classList.remove("dragover");
  loadJsonFile(e.dataTransfer.files[0]);
});

window.addEventListener("paste", (e) => {
  const text = e.clipboardData?.getData("text")?.trim();
  if (!text) return;
  try {
    loadAstData(JSON.parse(text), "clipboard.json");
  } catch (err) {
    alert(`Invalid pasted JSON: ${err.message}`);
  }
});

window.addEventListener("resize", () => fitView(false));

loadAstData(SAMPLE_AST, "examples/factorial.c");
