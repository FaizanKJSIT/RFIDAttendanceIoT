var SS = SpreadsheetApp.openById('1s-4VrURTy4_xxKOfPfEdPyxm7bTEYk_E1dyKNPbz-vY');
var timezone = SS.getSpreadsheetTimeZone();

// ─── Demo flag ────────────────────────────────────────────────────────────────
// Set to false for demonstrations so attendance records every scan.
// Set to true for normal use so each student can only mark once per day.
var ENFORCE_DAILY_LIMIT = false;

function doPost(e) {
  var parsedData;
  try {
    parsedData = JSON.parse(e.postData.contents);
  } catch(f) {
    return ContentService.createTextOutput("Error parsing request body: " + f.message);
  }

  if (parsedData === undefined)
    return ContentService.createTextOutput("Error! Request body empty or in incorrect format.");

  var sheet   = SS.getSheetByName(parsedData.sheet_name);
  var dataArr = parsedData.values.split(",");

  var now       = new Date();
  var Curr_Date = Utilities.formatDate(now, timezone, "yyyy-MM-dd");
  var Curr_Time = Utilities.formatDate(now, timezone, "HH:mm:ss");

  var value0 = dataArr[0].toString().trim(); // Student ID
  var value1 = dataArr[1].toString().trim(); // First Name
  var value2 = dataArr[2].toString().trim(); // Last Name
  var value3 = dataArr[3].toString().trim(); // Department
  var value4 = dataArr[4].toString().trim(); // Class

  // ── Entry/Exit toggle ───────────────────────────────────────────────────────
  let status = "ENTERED";
  const sheetData = sheet.getDataRange().getValues().filter(row => row[0] !== "" && row[2] !== "");
  for (let i = sheetData.length - 1; i > 0; i--) {
    if (String(sheetData[i][2]) === value0) {
      status = (sheetData[i][7].toString().trim() === "ENTERED") ? "EXITED" : "ENTERED";
      break;
    }
  }

  // ── Daily limit check ───────────────────────────────────────────────────────
  // Skipped entirely when ENFORCE_DAILY_LIMIT is false (demo mode)
  if (ENFORCE_DAILY_LIMIT && status === "ENTERED") {
    if (hasAttendanceToday(sheet, value0, Curr_Date)) {
      return ContentService.createTextOutput("duplicate");
    }
  }

  if (parsedData.command === "append_row") {
    sheet.appendRow([Curr_Date, Curr_Time, value0, value1, value2, value3, value4, status]);
    SpreadsheetApp.flush();

    // Only update attendance sheet on ENTERED — EXITED just logs, never increments
    var result = "Success";
    if (status === "ENTERED") {
      result = "Success:" + updateAttendanceSheet(value0, value1, value2, value3, value4);
    }
    return ContentService.createTextOutput(result);
  }

  return ContentService.createTextOutput("Unknown command");
}

// ─── Check if student already has an ENTERED record today ─────────────────────
function hasAttendanceToday(sheet, studentId, today) {
  var data = sheet.getDataRange().getValues();
  for (var i = 1; i < data.length; i++) {
    var rowDate   = Utilities.formatDate(new Date(data[i][0]), timezone, "yyyy-MM-dd");
    var rowId     = String(data[i][2]).trim();
    var rowStatus = String(data[i][7]).trim();
    if (rowDate === today && rowId === studentId && rowStatus === "ENTERED")
      return true;
  }
  return false;
}

// ─── Attendance Sheet Updater ──────────────────────────────────────────────────
function updateAttendanceSheet(studentId, firstName, lastName, dept, year) {
  var attSheet = SS.getSheetByName("Attendance");
  if (!attSheet) return "error: Attendance sheet not found";

  // Read total days lookup from columns I & J
  var lookupData   = attSheet.getRange("I:J").getValues();
  var totalDaysMap = {};
  for (var i = 1; i < lookupData.length; i++) {
    var cls  = lookupData[i][0].toString().trim();
    var days = Number(lookupData[i][1]);
    if (cls !== "" && days > 0) totalDaysMap[cls] = days;
  }

  var classKey  = year + "-" + dept;
  var totalDays = totalDaysMap[classKey] || 120;

  // Search for student in column A
  var attData = attSheet.getDataRange().getValues();
  for (var r = 1; r < attData.length; r++) {
    if (String(attData[r][0]).trim() === String(studentId).trim()) {
      var newCount   = Number(attData[r][5]) + 1;
      var percentage = ((newCount / totalDays) * 100).toFixed(1) + "%";
      attSheet.getRange(r + 1, 6, 1, 2).setValues([[newCount, percentage]]);
      SpreadsheetApp.flush();
      return "updated";
    }
  }

  // New student
  var percentage = ((1 / totalDays) * 100).toFixed(1) + "%";
  var lastRow = attSheet.getRange("A:A").getValues().filter(String).length + 1;
  attSheet.getRange(lastRow, 1, 1, 7).setValues([[studentId, firstName, lastName, dept, year, 1, percentage]]);
  SpreadsheetApp.flush();
  return "added";
}
