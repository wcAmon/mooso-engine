// 這個房間在 Nomen Land 伺服器上的程式：排行榜。
// 頁面在一場結束時送 {t:"score", kills, time, won}；這裡存進房間自己的資料庫，再把前 10 名送給所有人。
// 成績是頁面回報的（不是伺服器算的），當成好玩的紀錄，不要拿來當作不能作弊的比賽成績。
const last = new Map();          // 每個人上一次送成績的時間（程式重啟就清空，沒關係）

async function top() {
  const { results } = await db.prepare("SELECT name, kills, time, won FROM scores ORDER BY won DESC, kills DESC, time ASC LIMIT 10").all();
  return results;
}

export async function onStart() {
  await db.prepare(
    "CREATE TABLE IF NOT EXISTS scores (id INTEGER PRIMARY KEY, pid TEXT NOT NULL, name TEXT NOT NULL, kills INTEGER NOT NULL, time INTEGER NOT NULL, won INTEGER NOT NULL, at INTEGER NOT NULL)"
  ).run();
}

export async function onPlayerJoin(player) {
  room.sendTo(player.id, { t: "scores", top: await top() });
}

export function onPlayerLeave(player) {
  last.delete(player.id);
}

export async function onMessage(player, msg) {
  // 別的版本的頁面、或任何人，都可能送別的東西來：先檢查
  if (!msg || msg.t !== "score") return;
  const now = Date.now();
  if (now - (last.get(player.id) || 0) < 5000) return;          // 一個人 5 秒最多一筆
  last.set(player.id, now);
  const kills = Math.max(0, Math.min(1000000, Math.floor(Number(msg.kills) || 0)));
  const time = Math.max(0, Math.min(86400, Math.floor(Number(msg.time) || 0)));
  const won = msg.won === true ? 1 : 0;
  if (player.test) {                                             // 測試玩家不留紀錄
    room.sendTo(player.id, { t: "scores", top: await top() });
    return;
  }
  // 名字用房間說的那一個，不用頁面寫的；值一律用 ? 帶進去
  await db.batch([
    db.prepare("INSERT INTO scores (pid, name, kills, time, won, at) VALUES (?, ?, ?, ?, ?, ?)").bind(String(player.id), String(player.name).slice(0, 20), kills, time, won, now),
    db.prepare("DELETE FROM scores WHERE id NOT IN (SELECT id FROM scores ORDER BY won DESC, kills DESC, time ASC LIMIT 200)"),
  ]);
  room.broadcast({ t: "scores", top: await top() });
}
