#!/usr/bin/env lua5.5
-- Integration tests for the tam-giza non-interactive CLI.
--
--   lua5.5 tests/test_cli.lua ./build/tam-giza
--
-- Uses only the Lua 5.5 standard library. Every test runs in its own
-- temporary workspace, removed on exit (including on failure).

local bin = arg[1]
if not bin then
  io.stderr:write("usage: test_cli.lua <tam-giza binary>\n")
  os.exit(2)
end

local failures = 0
local pipe = assert(io.popen("mktemp -d /tmp/opencode/giza-cli-tests-XXXXXX"))
local tmp_dir = assert(pipe:read("*l"))
pipe:close()
assert(tmp_dir and tmp_dir ~= "", "mktemp failed")

local function shquote(s)
  return "'" .. tostring(s):gsub("'", "'\\''") .. "'"
end

local function cleanup()
  if tmp_dir then os.execute("rm -rf " .. shquote(tmp_dir)) end
end

local function fail(msg)
  io.stderr:write("FAIL " .. msg .. "\n")
  failures = failures + 1
end

local function check(cond, msg)
  if not cond then fail(msg) end
  return cond
end

local function eq(actual, expected, msg)
  if actual ~= expected then
    fail(string.format("%s: got %q, expected %q", msg, tostring(actual), tostring(expected)))
  end
end

local function path(ws, rel)
  return ws .. "/" .. rel
end

local function read_file(p)
  local f = io.open(p, "rb")
  if not f then return nil end
  local s = f:read("*a")
  f:close()
  return s
end

local function write_file(p, content)
  local f = assert(io.open(p, "wb"))
  assert(f:write(content))
  assert(f:close())
end

local function exists(p)
  return os.execute("test -e " .. shquote(p)) == true
end

local function run(args, opts)
  opts = opts or {}
  local out = path(tmp_dir, "stdout")
  local err = path(tmp_dir, "stderr")
  local cmd = shquote(bin)
  for _, a in ipairs(args) do cmd = cmd .. " " .. shquote(a) end
  cmd = cmd .. " >" .. shquote(out) .. " 2>" .. shquote(err)
  if opts.env then
    for k, v in pairs(opts.env) do
      cmd = "env " .. shquote(k .. "=" .. tostring(v)) .. " " .. cmd
    end
  end
  local ok, how, code = os.execute(cmd)
  local rc
  if type(ok) == "number" then rc = ok
  elseif ok then rc = 0
  elseif how == "exit" then rc = code
  else rc = 1
  end
  return rc, read_file(out) or "", read_file(err) or ""
end

local counter = 0
local function fresh_ws()
  counter = counter + 1
  local ws = path(tmp_dir, "ws-" .. counter)
  local rc, out, err = run({ "init", "-w", ws })
  eq(rc, 0, "init " .. ws .. " (stderr: " .. err .. ")")
  return ws
end

local function test(name, fn)
  local ok, msg = pcall(fn)
  if not ok then fail(name .. ": error: " .. tostring(msg)) end
end

local function has(text, needle)
  return text:find(needle, 1, true) ~= nil
end

test("version, help and usage errors", function()
  local rc, out = run({ "--version" })
  eq(rc, 0, "--version exit")
  check(has(out, "tam-giza "), "--version prints version")

  rc, out = run({ "--help" })
  eq(rc, 0, "--help exit")
  check(has(out, "init") and has(out, "check"), "--help lists commands")

  rc = select(1, run({ "--bogus" }))
  eq(rc, 2, "unknown global option exit")

  rc = select(1, run({ "frobnicate" }))
  eq(rc, 2, "unknown command exit")

  rc = select(1, run({ "add", "--today", "not-a-date", "Task" }))
  eq(rc, 2, "invalid --today exit")
end)

test("--binds and --tui without a terminal", function()
  local rc, out = run({ "--binds" })
  eq(rc, 0, "--binds exit")
  check(has(out, "new\tNew task"), "--binds lists the new action")
  check(has(out, "guidance\tGuide"), "--binds lists guidance")

  rc, out = run({ "--tui", "--binds" })
  eq(rc, 0, "--tui --binds exit")
  check(has(out, "reload\tReload workspace"), "--tui --binds lists reload")

  local ws = fresh_ws()
  rc, _, err = run({ "--tui", "-w", ws })
  eq(rc, 1, "--tui without a terminal exit")
  check(has(err, "needs a terminal"), "--tui without a terminal message")

  rc = select(1, run({ "--tui", "extra", "-w", ws }))
  eq(rc, 2, "--tui with an argument exit")
end)

test("init creates valid workspace and refuses duplicates", function()
  local ws = path(tmp_dir, "init-ws")
  local rc, _, err = run({ "init", "-w", ws })
  eq(rc, 0, "init exit (stderr: " .. err .. ")")
  check(exists(path(ws, "giza.conf")), "giza.conf created")
  check(exists(path(ws, "projects")), "projects/ created")
  check(exists(path(ws, "tasks")), "tasks/ created")
  rc = select(1, run({ "-w", ws, "check" }))
  eq(rc, 0, "check on fresh workspace")

  rc = select(1, run({ "init", "-w", ws }))
  eq(rc, 1, "duplicate init exit")
end)

test("capture generates monotonic t-YYYYMMDD-NNNN IDs", function()
  local ws = fresh_ws()
  local rc, out, err = run({ "-w", ws, "--today", "2027-01-02", "add", "Buy shipping labels" })
  eq(rc, 0, "first add exit (stderr: " .. err .. ")")
  eq(out, "t-20270102-0001\n", "first generated ID")
  check(exists(path(ws, "tasks/t-20270102-0001.md")), "first task file exists")

  rc, out = run({ "-w", ws, "--today", "2027-01-02", "add", "Order envelopes" })
  eq(rc, 0, "second add exit")
  eq(out, "t-20270102-0002\n", "second generated ID")
  check(exists(path(ws, "tasks/t-20270102-0002.md")), "second task file exists")

  rc, out = run({ "-w", ws, "list", "inbox", "--today", "2027-01-02", "--tsv" })
  eq(rc, 0, "list inbox exit")
  local lines = {}
  for line in out:gmatch("[^\n]+") do lines[#lines + 1] = line end
  eq(#lines, 2, "inbox row count")
  local fields = {}
  for f in lines[1]:gmatch("[^\t]*") do fields[#fields + 1] = f end
  eq(#fields, 11, "task TSV field count")
  eq(fields[2], "t-20270102-0001", "TSV ID column")
  eq(fields[3], "inbox", "TSV state column")
  eq(fields[11], "Buy shipping labels", "TSV title column")
end)

test("clarify / refile via edit", function()
  local ws = fresh_ws()
  write_file(path(ws, "projects/ops.md"),
    "format: 1\nid: p-ops\nslug: ops\nname: Operations\nstatus: active\n" ..
    "created_at: 2026-12-01T00:00:00Z\nupdated_at: 2026-12-01T00:00:00Z\n---\nInternal ops.\n")

  local rc, out, err = run({ "-w", ws, "--today", "2026-12-31", "add", "Refill label printer" })
  eq(rc, 0, "add exit (stderr: " .. err .. ")")
  local id = out:gsub("\n$", "")
  eq(id, "t-20261231-0001", "added ID")

  rc, _, err = run({ "-w", ws, "edit", id, "--state", "next", "--project", "ops",
                     "--add-tag", "ops", "--priority", "high", "--due", "2027-01-05",
                     "--resume-note", "Check toner level first" })
  eq(rc, 0, "edit exit (stderr: " .. err .. ")")

  rc, out = run({ "-w", ws, "list", "inbox", "--today", "2026-12-31", "--tsv" })
  eq(rc, 0, "inbox exit")
  eq(out, "", "inbox empty after refile")

  rc, out = run({ "-w", ws, "list", "next", "--today", "2026-12-31", "--tsv" })
  eq(rc, 0, "next exit")
  check(has(out, id) and has(out, "\tops\t"), "refiled task in next")

  rc, out, err = run({ "-w", ws, "show", id })
  eq(rc, 0, "show exit (stderr: " .. err .. ")")
  check(has(out, "state: next") and has(out, "project: ops") and
        has(out, "priority: high") and has(out, "due: 2027-01-05") and
        has(out, "resume_note: Check toner level first"), "show reflects edit")
end)

test("date filters across midnight", function()
  local ws = fresh_ws()
  for _, spec in ipairs({
    { "--scheduled", "2027-01-01", "Scheduled task" },
    { "--due", "2027-01-01", "Due task" },
    { "--wait-until", "2027-01-01", "Deferred task" },
  }) do
    local rc, _, err = run({ "-w", ws, "--today", "2026-12-31", "add",
                             "--state", "next", spec[1], spec[2], spec[3] })
    eq(rc, 0, "add " .. spec[3] .. " (stderr: " .. err .. ")")
  end

  local rc, out = run({ "-w", ws, "list", "today", "--today", "2026-12-31", "--tsv" })
  eq(rc, 0, "today 12-31 exit")
  eq(out, "", "no tasks in today on 12-31")

  rc, out = run({ "-w", ws, "list", "waiting", "--today", "2026-12-31", "--tsv" })
  eq(rc, 0, "waiting 12-31 exit")
  check(has(out, "Deferred task"), "deferred task waiting on 12-31")

  rc, out = run({ "-w", ws, "list", "today", "--today", "2027-01-01", "--tsv" })
  eq(rc, 0, "today 01-01 exit")
  check(has(out, "Scheduled task") and has(out, "Due task") and
        not has(out, "Deferred task"), "scheduled and due enter today, deferred does not")

  rc, out = run({ "-w", ws, "list", "waiting", "--today", "2027-01-01", "--tsv" })
  eq(rc, 0, "waiting 01-01 exit")
  eq(out, "", "deferred task leaves waiting on its wait_until date")

  -- list with no view defaults to today
  rc, out = run({ "-w", ws, "list", "--today", "2027-01-01", "--tsv" })
  eq(rc, 0, "default list exit")
  check(has(out, "Scheduled task"), "list defaults to today")
end)

test("blocking resolution", function()
  local ws = fresh_ws()
  local rc, out, err = run({ "-w", ws, "--today", "2026-12-31", "add",
                             "--state", "next", "Finish quote" })
  eq(rc, 0, "add blocker (stderr: " .. err .. ")")
  local a = out:gsub("\n$", "")
  rc, out, err = run({ "-w", ws, "--today", "2026-12-31", "add",
                       "--state", "next", "--blocked-by", a, "Send quote" })
  eq(rc, 0, "add dependent (stderr: " .. err .. ")")
  local b = out:gsub("\n$", "")

  rc, out = run({ "-w", ws, "list", "waiting", "--today", "2026-12-31", "--tsv" })
  eq(rc, 0, "waiting exit")
  check(has(out, b) and has(out, "blocked"), "dependent is waiting with reason")

  rc, out = run({ "-w", ws, "list", "next", "--today", "2026-12-31", "--tsv" })
  eq(rc, 0, "next exit")
  check(not has(out, b), "dependent excluded from next")

  rc, out, err = run({ "-w", ws, "--today", "2026-12-31", "done", a })
  eq(rc, 0, "done blocker exit (stderr: " .. err .. ")")
  check(has(out, a .. " -> done") and has(out, b .. " -> unblocked"),
        "done reports unblocked dependent")

  rc, out = run({ "-w", ws, "list", "waiting", "--today", "2026-12-31", "--tsv" })
  eq(rc, 0, "waiting after done exit")
  check(not has(out, b), "dependent leaves waiting")

  rc, out = run({ "-w", ws, "list", "next", "--today", "2026-12-31", "--tsv" })
  eq(rc, 0, "next after done exit")
  check(has(out, b), "dependent enters next")
end)

test("dependency cycle rejection", function()
  local ws = fresh_ws()
  local rc, out = run({ "-w", ws, "--today", "2026-12-31", "add", "--state", "next", "A" })
  eq(rc, 0, "add A")
  local a = out:gsub("\n$", "")
  rc, out = run({ "-w", ws, "--today", "2026-12-31", "add", "--state", "next",
                  "--blocked-by", a, "B" })
  eq(rc, 0, "add B")
  local b = out:gsub("\n$", "")
  local before = read_file(path(ws, "tasks/" .. a .. ".md"))

  rc, _, _ = run({ "-w", ws, "edit", a, "--add-blocker", b })
  eq(rc, 1, "cycle edit exit")
  eq(read_file(path(ws, "tasks/" .. a .. ".md")), before, "cycle leaves A unchanged")
end)

test("WIP advisory warning does not fail commands", function()
  local ws = fresh_ws()
  write_file(path(ws, "giza.conf"), "format: 1\ndefault_wip_limit: 1\nstale_days: 14\n")
  for _, title in ipairs({ "First", "Second" }) do
    local rc, _, err = run({ "-w", ws, "--today", "2026-12-31", "add",
                             "--state", "doing", title })
    eq(rc, 0, "add doing " .. title .. " exit")
    if title == "Second" then
      check(has(err, "advisory") and has(err, "WIP"), "add emits WIP advisory on stderr")
    end
  end
  local rc, _, err = run({ "-w", ws, "list", "today", "--today", "2026-12-31", "--tsv" })
  eq(rc, 0, "list over WIP exit")
  check(has(err, "advisory"), "list emits WIP advisory")

  rc, _, err = run({ "-w", ws, "check" })
  eq(rc, 0, "check with advisory WIP alone exits 0")
  check(has(err, "advisory"), "check emits WIP advisory")
end)

test("stale, search and TSV", function()
  local ws = fresh_ws()
  write_file(path(ws, "tasks/t-20261201-0001.md"),
    "format: 1\nid: t-20261201-0001\ntitle: Draft quote\nstate: next\n" ..
    "tags: client-a, ops\nwaiting_on: Sam\nresume_note: Draft in quotes/\n" ..
    "created_at: 2026-12-01T00:00:00Z\nupdated_at: 2026-12-01T00:00:00Z\n---\n" ..
    "Body mentions QUOTES verbatim.\n")

  local rc, out = run({ "-w", ws, "list", "stale", "--today", "2026-12-31",
                        "--stale-days", "10", "--tsv" })
  eq(rc, 0, "stale exit")
  check(has(out, "t-20261201-0001") and has(out, "\t30\t"), "stale task detected with age 30")

  rc, out = run({ "-w", ws, "list", "stale", "--today", "2026-12-31",
                  "--stale-days", "0", "--tsv" })
  eq(rc, 0, "stale disabled exit")
  eq(out, "", "stale_days=0 disables stale flagging")

  rc, out = run({ "-w", ws, "list", "search", "quotes", "--today", "2026-12-31", "--tsv" })
  eq(rc, 0, "search exit")
  check(has(out, "t-20261201-0001"), "case-insensitive search hits body/resume_note")

  rc, out = run({ "-w", ws, "list", "all", "--tag", "CLIENT-A",
                  "--today", "2026-12-31", "--tsv" })
  eq(rc, 0, "tag filter exit")
  check(has(out, "t-20261201-0001"), "case-insensitive tag filter")

  local first = out:match("^[^\n]*")
  local _, tabs = first:gsub("\t", "")
  eq(tabs + 1, 11, "all-view TSV field count (line: " .. tostring(first) .. ")")
end)

test("workspace validation and --clean-tmp", function()
  local ws = fresh_ws()
  write_file(path(ws, "tasks/t-20261230-0001.md"),
    "format: 1\nid: t-20261230-0001\ntitle: Real task\nstate: next\n" ..
    "blocked_by: t-20261230-9999\nproject: p-missing\n" ..
    "created_at: 2026-12-30T00:00:00Z\nupdated_at: 2026-12-30T00:00:00Z\n---\nKeep me.\n")
  write_file(path(ws, "tasks/t-20261230-0002.md.tmp.999"), "interrupted write\n")
  write_file(path(ws, "tasks/t-20261230-0003.md"),
    "format: 2\nid: t-20261230-0003\ntitle: Future format\nstate: next\n" ..
    "created_at: 2026-12-30T00:00:00Z\nupdated_at: 2026-12-30T00:00:00Z\n---\nNewer.\n")

  local rc, out, err = run({ "-w", ws, "check" })
  eq(rc, 1, "check with structural issues exits 1")
  check(has(out, "stray temporary file") and has(out, "broken blocked_by") and
        has(out, "broken project link") and has(out, "read-only newer format"),
        "check reports all planted issues (stdout: " .. out .. ", stderr: " .. err .. ")")

  rc, _, _ = run({ "-w", ws, "edit", "t-20261230-0003", "--title", "Changed" })
  eq(rc, 4, "edit on higher-format record exits 4")

  rc, out = run({ "-w", ws, "check", "--clean-tmp" })
  eq(rc, 1, "check --clean-tmp still reports other issues")
  check(has(out, "Removed stray temp file tasks/t-20261230-0002.md.tmp.999"),
        "--clean-tmp reports removal")
  check(not exists(path(ws, "tasks/t-20261230-0002.md.tmp.999")), "stray tmp removed")
  check(exists(path(ws, "tasks/t-20261230-0001.md")), "real task untouched")
  check(not has(out, "stray temporary file"), "stray tmp no longer reported")
end)

test("zero-data-loss round-trip", function()
  local ws = fresh_ws()
  local body = "Line one.\n\nTrailing spaces   \n"
  write_file(path(ws, "tasks/t-20261230-0001.md"),
    "format: 1\nid: t-20261230-0001\ntitle: Keep details\nstate: inbox\n" ..
    "x_keep: value\nx_owner: Fred\n" ..
    "created_at: 2026-12-30T00:00:00Z\nupdated_at: 2026-12-30T00:00:00Z\n---\n" .. body)

  local rc, _, err = run({ "-w", ws, "edit", "t-20261230-0001", "--state", "next" })
  eq(rc, 0, "edit exit (stderr: " .. err .. ")")
  local content = read_file(path(ws, "tasks/t-20261230-0001.md"))
  check(has(content, "x_keep: value") and has(content, "x_owner: Fred"),
        "unknown header fields survive edit")
  check(has(content, body), "body whitespace survives edit")

  rc, _, err = run({ "-w", ws, "done", "t-20261230-0001" })
  eq(rc, 0, "done exit (stderr: " .. err .. ")")
  content = read_file(path(ws, "tasks/t-20261230-0001.md"))
  check(has(content, "x_keep: value") and has(content, "x_owner: Fred"),
        "unknown header fields survive done")
  check(has(content, body), "body whitespace survives done")
end)

test("milestones and recurrence (0.3.0)", function()
  local ws = fresh_ws()
  write_file(path(ws, "projects/ops.md"),
    "format: 1\nid: p-ops\nslug: ops\nname: Operations\nstatus: active\n" ..
    "created_at: 2026-12-01T00:00:00Z\nupdated_at: 2026-12-01T00:00:00Z\n---\nInternal ops.\n")

  -- A new milestone's baseline defaults to its first target.
  local rc, out, err = run({ "-w", ws, "--today", "2027-01-31", "milestone", "add",
    "--project", "ops", "--name", "Quote sent", "--target", "2027-01-31",
    "--condition", "Client confirms in writing" })
  eq(rc, 0, "milestone add exit (stderr: " .. err .. ")")
  local mid = out:gsub("\n$", "")
  eq(mid, "m-20270131-0001", "generated milestone ID")
  check(exists(path(ws, "milestones/m-20270131-0001.md")), "milestone file exists")
  local mcontent = read_file(path(ws, "milestones/m-20270131-0001.md"))
  check(has(mcontent, "baseline_date: 2027-01-31"), "baseline defaults to target")

  -- Moving only the forecast creates slip against the preserved baseline.
  rc, _, err = run({ "-w", ws, "milestone", "edit", mid, "--target", "2027-02-14" })
  eq(rc, 0, "milestone edit exit (stderr: " .. err .. ")")
  rc, out, err = run({ "-w", ws, "--today", "2027-02-20", "milestone", "show", mid })
  eq(rc, 0, "milestone show exit (stderr: " .. err .. ")")
  check(has(out, "slip_days: 14"), "show reports 14 days of slip")
  check(has(out, "overdue: true"), "open past-target milestone is overdue")
  check(has(out, "baseline_date: 2027-01-31"), "show keeps baseline")

  rc, out = run({ "-w", ws, "--today", "2027-02-20", "list", "milestones", "--tsv" })
  eq(rc, 0, "list milestones exit")
  check(has(out, "m-20270131-0001\topen\tops\t2027-02-14\t2027-01-31\t14\t"),
        "milestone TSV row")

  -- Bad inputs are refused.
  rc = select(1, run({ "-w", ws, "--today", "2027-01-31", "milestone", "add",
    "--project", "nope", "--name", "X" }))
  eq(rc, 1, "milestone add with unknown project exits 1")
  rc = select(1, run({ "-w", ws, "--today", "2027-01-31", "milestone", "add",
    "--project", "ops", "--name", "X", "--target", "2027-02-30" }))
  eq(rc, 2, "milestone add with invalid date exits 2")

  -- A recurring task linked to the milestone.
  rc, out, err = run({ "-w", ws, "--today", "2027-01-31", "add",
    "--scheduled", "2027-01-31", "--due", "2027-02-02", "--state", "next",
    "--milestone", mid, "--repeat", "fixed 1mo", "Submit timesheet" })
  eq(rc, 0, "recurring add exit (stderr: " .. err .. ")")
  local tid = out:gsub("\n$", "")
  eq(tid, "t-20270131-0001", "recurring task ID")

  rc, out, err = run({ "-w", ws, "show", tid })
  eq(rc, 0, "task show exit (stderr: " .. err .. ")")
  check(has(out, "milestone: " .. mid .. " (Quote sent)"), "show names milestone")
  check(has(out, "repeat: fixed 1mo"), "show prints repeat rule")

  rc, out, err = run({ "-w", ws, "add", "--repeat", "whenever", "Bad rule" })
  eq(rc, 2, "invalid repeat rule exits 2")
  rc = select(1, run({ "-w", ws, "add", "--milestone", "m-nope", "Bad link" }))
  eq(rc, 1, "unknown milestone exits 1")

  -- Completing on the anchor date spawns the Feb 28 successor (no drift:
  -- the following one would be Mar 31, covered by the query tests).
  rc, out, err = run({ "-w", ws, "--today", "2027-01-31", "done", tid })
  eq(rc, 0, "done exit (stderr: " .. err .. ")")
  check(has(out, "successor: t-20270131-0002"), "done reports successor")
  local succ = read_file(path(ws, "tasks/t-20270131-0002.md"))
  check(succ ~= nil and has(succ, "scheduled: 2027-02-28"),
        "successor scheduled Feb 28 (month-end clamp)")
  check(succ ~= nil and has(succ, "due: 2027-03-02"), "successor due keeps offset")
  check(succ ~= nil and has(succ, "repeat: fixed 1mo"), "successor keeps rule")
  check(succ ~= nil and has(succ, "milestone: " .. mid), "successor keeps milestone")

  -- Completing again must not spawn a second successor.
  rc, out, err = run({ "-w", ws, "--today", "2027-01-31", "done", tid })
  eq(rc, 0, "second done exit (stderr: " .. err .. ")")
  check(not has(out, "successor:"), "second done spawns nothing")
  check(not exists(path(ws, "tasks/t-20270131-0003.md")), "no third task file")

  -- Cancelling a recurring task never spawns.
  rc, out = run({ "-w", ws, "--today", "2027-01-31", "done", "t-20270131-0002",
                  "--cancel" })
  eq(rc, 0, "cancel exit")
  check(not has(out, "successor:"), "cancel spawns nothing")
  check(not exists(path(ws, "tasks/t-20270131-0003.md")), "cancel made no successor")

  -- Milestone progress now counts one explicit completion.
  rc, out = run({ "-w", ws, "--today", "2027-02-20", "milestone", "show", mid })
  eq(rc, 0, "milestone show after done")
  check(has(out, "done: 1"), "progress counts the completion")
  check(has(out, "cancelled: 1"), "progress counts the cancellation separately")

  -- Editing the successor's repeat off, then completing, spawns nothing.
  rc, _, err = run({ "-w", ws, "edit", "t-20270131-0002", "--state", "next",
                     "--repeat", "none" })
  eq(rc, 0, "edit repeat off exit (stderr: " .. err .. ")")
  rc, out = run({ "-w", ws, "--today", "2027-02-28", "done", "t-20270131-0002" })
  eq(rc, 0, "done after repeat off")
  check(not has(out, "successor:"), "repeat off spawns nothing")

  rc, out = run({ "-w", ws, "check" })
  eq(rc, 0, "check passes on the 0.3.0 workspace (stderr/out: " .. out .. ")")
end)

test("fixed monthly cadence keeps the anchor day (B1)", function()
  local ws = fresh_ws()
  local rc, out, err = run({ "-w", ws, "--today", "2027-01-31", "add",
    "--state", "next", "--scheduled", "2027-01-31", "--due", "2027-02-02",
    "--repeat", "fixed 1mo", "Submit timesheet" })
  eq(rc, 0, "B1 add exit (stderr: " .. err .. ")")
  local tid = out:gsub("\n$", "")
  local orig = read_file(path(ws, "tasks/" .. tid .. ".md"))
  check(orig ~= nil and has(orig, "repeat_anchor: 2027-01-31"),
        "new recurring task records its anchor")

  rc, out, err = run({ "-w", ws, "--today", "2027-01-31", "done", tid })
  eq(rc, 0, "B1 first done exit (stderr: " .. err .. ")")
  local succ_id = out:match("successor: (%S+)")
  check(succ_id ~= nil, "B1 first done reports a successor")
  local succ = succ_id and read_file(path(ws, "tasks/" .. succ_id .. ".md"))
  check(succ ~= nil and has(succ, "scheduled: 2027-02-28"),
        "B1 successor clamps to Feb 28")
  check(succ ~= nil and has(succ, "repeat_anchor: 2027-01-31"),
        "B1 successor keeps the Jan 31 anchor")
  check(succ ~= nil and has(succ, "repeat_of: " .. tid),
        "B1 successor links back to its source")

  rc, out, err = run({ "-w", ws, "--today", "2027-02-28", "done", succ_id })
  eq(rc, 0, "B1 second done exit (stderr: " .. err .. ")")
  local third_id = out:match("successor: (%S+)")
  check(third_id ~= nil, "B1 second done reports a successor")
  local third = third_id and read_file(path(ws, "tasks/" .. third_id .. ".md"))
  check(third ~= nil and has(third, "scheduled: 2027-03-31"),
        "B1 March occurrence is Mar 31, not Mar 28")
  check(third ~= nil and has(third, "due: 2027-04-02"),
        "B1 March due keeps its offset")

  rc, out, err = run({ "-w", ws, "--today", "2027-03-31", "done", third_id })
  eq(rc, 0, "B1 third done exit (stderr: " .. err .. ")")
  local fourth_id = out:match("successor: (%S+)")
  local fourth = fourth_id and read_file(path(ws, "tasks/" .. fourth_id .. ".md"))
  check(fourth ~= nil and has(fourth, "scheduled: 2027-04-30"),
        "B1 April occurrence clamps to Apr 30")
  check(fourth ~= nil and has(fourth, "due: 2027-05-02"),
        "B1 April due keeps its offset")
end)

test("retrying done heals a missing successor (B2)", function()
  local ws = fresh_ws()
  local rc, out, err = run({ "-w", ws, "--today", "2027-01-31", "add",
    "--state", "next", "--scheduled", "2027-01-31", "--due", "2027-02-02",
    "--repeat", "fixed 1mo", "Submit timesheet" })
  eq(rc, 0, "B2 add exit (stderr: " .. err .. ")")
  local tid = out:gsub("\n$", "")
  rc, out, err = run({ "-w", ws, "--today", "2027-01-31", "done", tid })
  eq(rc, 0, "B2 first done exit (stderr: " .. err .. ")")
  local succ_id = out:match("successor: (%S+)")
  check(succ_id ~= nil, "B2 first done reports a successor")

  -- Simulate the failed successor save: parent saved done, successor
  -- never reached disk. A retry must recreate exactly one successor.
  succ_id = succ_id or "t-20270131-0002"
  os.remove(path(ws, "tasks/" .. succ_id .. ".md"))
  rc, out, err = run({ "-w", ws, "--today", "2027-01-31", "done", tid })
  eq(rc, 0, "B2 heal retry exit (stderr: " .. err .. ")")
  local healed_id = out:match("successor: (%S+)")
  check(healed_id ~= nil, "B2 retry reports the healed successor")
  local healed = healed_id and read_file(path(ws, "tasks/" .. healed_id .. ".md"))
  check(healed ~= nil and has(healed, "scheduled: 2027-02-28"),
        "B2 healed successor scheduled Feb 28")

  -- A further retry spawns nothing more.
  rc, out = run({ "-w", ws, "--today", "2027-01-31", "done", tid })
  eq(rc, 0, "B2 second retry exit")
  check(not has(out, "successor:"), "B2 second retry spawns nothing")
  check(not exists(path(ws, "tasks/t-20270131-0003.md")), "B2 no extra task file")

  -- Successor saved but crash before the parent save: parent still
  -- open on disk next to its successor. Completing it must reuse the
  -- existing successor, not spawn a second one.
  local parent = read_file(path(ws, "tasks/" .. tid .. ".md"))
  check(parent ~= nil and parent:find("state: done", 1, true) ~= nil,
        "B2 parent saved done before crash simulation")
  if parent then
    write_file(path(ws, "tasks/" .. tid .. ".md"),
               (parent:gsub("state: done", "state: next")))
  end
  rc, out, err = run({ "-w", ws, "--today", "2027-01-31", "done", tid })
  eq(rc, 0, "B2 crash-state retry exit (stderr: " .. err .. ")")
  check(has(out, "successor: " .. (healed_id or succ_id)),
        "B2 crash-state retry reuses the saved successor")
  check(not exists(path(ws, "tasks/t-20270131-0003.md")),
        "B2 crash-state retry spawns no duplicate")
  rc, out = run({ "-w", ws, "show", tid })
  check(has(out, "state: done"), "B2 parent ends done")
end)

test("time tracking and bookkeeping export (0.3.1)", function()
  local ws = fresh_ws()
  local rc, out, err

  rc, out = run({ "-w", ws, "--today", "2027-01-15", "add",
                  "--state", "next", "Widget job" })
  eq(rc, 0, "time: add task exit")
  local tid = out:gsub("^%s+", ""):gsub("%s+$", "")
  eq(tid, "t-20270115-0001", "time: task id")

  -- Manual interval lands in the monthly ledger with a stable ID.
  rc, out, err = run({ "-w", ws, "time", "add",
                       "--from", "2027-01-15T09:00:00Z",
                       "--to", "2027-01-15T10:30:00Z",
                       "--task", tid, "--billable",
                       "--note", "Drafting, quote" })
  eq(rc, 0, "time: add entry exit (stderr: " .. err .. ")")
  check(has(out, "e-20270115-0001 added"), "time: entry id from start date")
  local ledger = read_file(path(ws, "time/2027-01.tsv"))
  check(ledger ~= nil and has(ledger, "e-20270115-0001\tt-20270115-0001"),
        "time: ledger file holds the entry")

  -- Timer: start, refuse a second start, stop.
  rc, out = run({ "-w", ws, "time", "start", "--task", tid,
                  "--at", "2027-01-15T11:00:00Z" })
  eq(rc, 0, "time: start exit")
  check(has(out, "e-20270115-0002 started"), "time: timer entry id")
  rc, _, err = run({ "-w", ws, "time", "start",
                     "--at", "2027-01-15T11:05:00Z" })
  check(rc ~= 0, "time: second start refused")
  check(has(err, "timer already running"), "time: refusal names the timer")
  rc, out = run({ "-w", ws, "time", "stop",
                  "--at", "2027-01-15T11:45:00Z" })
  eq(rc, 0, "time: stop exit")
  check(has(out, "stopped") and has(out, "45min"), "time: stop reports duration")
  rc, _, err = run({ "-w", ws, "time", "stop" })
  check(rc ~= 0 and has(err, "no timer running"), "time: stop with none running")

  rc, out = run({ "-w", ws, "time", "list", "--tsv" })
  eq(rc, 0, "time: list exit")
  check(has(out, "e-20270115-0001") and has(out, "\t5400\t"),
        "time: list --tsv shows duration_seconds")

  -- First CSV export stamps receipts; correction bumps revision;
  -- re-export reconciles by ID + revision, never a duplicate line.
  local csv_path = path(ws, "export.csv")
  rc, out, err = run({ "-w", ws, "time", "export", "--format", "csv",
                       "--out", csv_path, "--at", "2027-01-15T12:00:00Z" })
  eq(rc, 0, "time: csv export exit (stderr: " .. err .. ")")
  local csv = read_file(csv_path) or ""
  check(has(csv, "id,task_id,project_id,start,end,billable,"
                 .. "duration_seconds,revision,exported_at,note"),
        "time: csv contract header")
  check(has(csv, ",5400,1,2027-01-15T12:00:00Z,\"Drafting, quote\""),
        "time: csv quotes a comma note and stamps the receipt")

  rc, out, err = run({ "-w", ws, "time", "correct", "e-20270115-0001",
                       "--to", "2027-01-15T11:00:00Z",
                       "--note", "Drafting, revised" })
  eq(rc, 0, "time: correct exit (stderr: " .. err .. ")")
  check(has(out, "corrected revision 2"), "time: correction bumps revision")

  local json_path = path(ws, "export.json")
  rc = run({ "-w", ws, "time", "correct", "e-20270115-0001",
             "--to", "2027-01-15T08:00:00Z" })
  check(rc ~= 0, "time: end before start refused")

  rc, out, err = run({ "-w", ws, "time", "export", "--format", "json",
                       "--out", json_path, "--at", "2027-01-15T13:00:00Z" })
  eq(rc, 0, "time: json export exit (stderr: " .. err .. ")")
  local json = read_file(json_path) or ""
  check(has(json, "\"contract\": 1"), "time: json contract version")
  check(has(json, "\"duration_seconds\": 7200"), "time: json corrected duration")
  check(has(json, "\"revision\": 2"), "time: json corrected revision")

  rc = run({ "-w", ws, "time", "export", "--format", "csv",
             "--out", csv_path, "--at", "2027-01-15T14:00:00Z" })
  eq(rc, 0, "time: re-export exit")
  csv = read_file(csv_path) or ""
  local _, count = csv:gsub("e%-20270115%-0001", "")
  eq(count, 1, "time: re-export has no duplicate entry line")

  rc, out = run({ "-w", ws, "show", "e-20270115-0001" })
  eq(rc, 0, "time: show entry exit")
  check(has(out, "revision: 2") and has(out, "exported_at: 2027-01-15T14:00:00Z"),
        "time: show reports revision and latest receipt")

  -- Date-bounded export and running-entry exclusion.
  rc = run({ "-w", ws, "time", "export", "--format", "csv", "--out", csv_path,
             "--from", "2027-02-01", "--to", "2027-02-28",
             "--at", "2027-02-01T12:00:00Z" })
  eq(rc, 0, "time: bounded export exit")
  csv = read_file(csv_path) or ""
  check(not has(csv, "e-20270115"), "time: bounded export excludes January")

  rc = run({ "-w", ws, "time", "start", "--at", "2027-01-16T09:00:00Z" })
  eq(rc, 0, "time: start for exclusion exit")
  rc = run({ "-w", ws, "time", "export", "--format", "csv", "--out", csv_path,
             "--at", "2027-01-16T10:00:00Z" })
  eq(rc, 0, "time: export with running exit")
  csv = read_file(csv_path) or ""
  check(not has(csv, "e-20270116"), "time: running entry excluded from export")
  rc = run({ "-w", ws, "time", "stop", "--at", "2027-01-16T09:30:00Z" })
  eq(rc, 0, "time: final stop exit")
end)

cleanup()
if failures > 0 then
  io.stderr:write(string.format("%d CLI test failure(s)\n", failures))
  os.exit(1)
end
print("CLI tests: all passed")
