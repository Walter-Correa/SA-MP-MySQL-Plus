/*
 * SA-MP-MySQL-Plus 1.2.0 - Examples.pwn
 *
 * A complete gamemode that uses every native of a_mysql.inc the way a real server would:
 *
 *   1.  Settings, connection options and two connection handles
 *   2.  Database schema from a .sql file (mysql_query_file)
 *   3.  Startup checks with a synchronous query (mysql_query)
 *   4.  Seed data from a .sql file in the background (mysql_tquery_file, several results)
 *   5.  Safe input: mysql_escape_string and mysql_format with %e
 *   6.  Reading a result: rows, fields, types, values, NULL, query information
 *   7.  Saved caches: keep a result after its callback (/top command)
 *   8.  Independent queries in parallel (mysql_pquery)
 *   9.  A transaction with ordered queries (mysql_tquery)
 *   10. Several statements in one query (MULTI_STATEMENTS)
 *   11. Player accounts with the ORM: load, register, log in, save
 *   12. ORM with an existing result (orm_apply_cache), NULL, saving some columns, and orm_delete
 *   13. Statements with ? parameters (from the script or a .sql file), and natives that return the value they read
 *   14. A transaction that is saved completely or not at all (mysql_transaction_*)
 *   15. Connection state, slow queries and statistics
 *
 * Requirements
 *   - SA-MP 0.3.7 (plugins/mysql.dll or mysql.so) or open.mp (components/mysql.dll or mysql.so).
 *   - A MySQL or MariaDB database. Change MYSQL_HOST, MYSQL_USER, MYSQL_PASSWORD, MYSQL_DATABASE and the
 *     SERVER_PORT line in Db_CreateOptions() to match yours. The user needs CREATE, SELECT, INSERT, UPDATE
 *     and DELETE on that database.
 *
 * What happens when it starts
 *   - The tables ex_players and ex_transfers are created when they do not exist.
 *   - Demo_Run() runs every example once and prints the results to the server console, so you can follow
 *     them without connecting a player. Every line starts with "[Examples]". The last line is
 *     "[Examples] all 15 examples finished". Running it again is safe: no account is duplicated and each run
 *     adds its transfers to ex_transfers.
 *   - Players who connect get an account (ex_players) that is saved when they leave. /top lists the
 *     best scores.
 *
 * In your own gamemode, keep the parts you need and remove Demo_Run().
 * Compiles with 0 warnings with the SA-MP include (pawncc 3.2.3664 and 3.10) and with the open.mp include
 * (pawncc 3.10). The same source works on both servers.
 */

// The open.mp include when your compiler has it, the SA-MP include otherwise.
#tryinclude <open.mp>
#if !defined _INC_open_mp
	#include <a_samp>
#endif
#include <a_mysql>

// -----------------------------------------------------------------------------
// 1. Settings, connection options and two connection handles
// -----------------------------------------------------------------------------

#define MYSQL_HOST      "127.0.0.1"
#define MYSQL_USER      "testuser"
#define MYSQL_PASSWORD  "testpass"
#define MYSQL_DATABASE  "samp_test"

#define COLOR_INFO      0x33CCFFFF

// One slot after the last player id: the startup demo uses it as a "virtual player",
// so it never touches the data of a real player (players stay connected across gmx).
#define DEMO_SLOT       MAX_PLAYERS
#define DEMO_TOTAL      15

new MySQL:g_Db = MYSQL_INVALID_HANDLE;      // gameplay queries
new MySQL:g_LogDb = MYSQL_INVALID_HANDLE;   // reports and logs, so they never wait behind gameplay queries

enum E_ACCOUNT
{
	aId,
	aName[MAX_PLAYER_NAME],
	aMoney,
	aScore,
	Float:aHealth,
	aLogins,
	bool:aLoggedIn,
	ORM:aOrm
};
new g_Account[MAX_PLAYERS + 1][E_ACCOUNT];

// Changes every time a slot connects or disconnects. A callback that carries an old value belongs to a
// player who already left, and is ignored (see OnAccountLoaded).
new g_RaceCheck[MAX_PLAYERS + 1];

// Result of the last leaderboard query, kept after its callback (see section 7).
new Cache:g_TopCache = MYSQL_INVALID_CACHE;
new g_TopLoadedAt;

// Statements with ? parameters: created once, used many times (see section 13).
new MySQLStmt:g_FindStmt = MYSQL_INVALID_STMT;
new MySQLStmt:g_MoneyStmt = MYSQL_INVALID_STMT;

new g_DemoDone;
new g_ParallelLeft;

Notify(playerid, const message[])
{
	if (playerid == DEMO_SLOT || !IsPlayerConnected(playerid))
	{
		printf("[Examples] %s", message);
	}
	else
	{
		SendClientMessage(playerid, COLOR_INFO, message);
	}
}

Demo_Finished(const example[])
{
	g_DemoDone++;
	printf("[Examples] (%d/%d) %s: OK", g_DemoDone, DEMO_TOTAL, example);
	if (g_DemoDone == DEMO_TOTAL)
	{
		printf("[Examples] all %d examples finished", DEMO_TOTAL);
	}
}

MySQLOpt:Db_CreateOptions(pool_size, bool:multi_statements)
{
	// An option set stays in memory until mysql_destroy_options (or until the plugin unloads).
	new MySQLOpt:options = mysql_init_options();
	mysql_set_option(options, SERVER_PORT, 3306);
	mysql_set_option(options, AUTO_RECONNECT, true);
	mysql_set_option(options, POOL_SIZE, pool_size);
	mysql_set_option(options, MULTI_STATEMENTS, multi_statements);
	return options;
}

bool:Db_Connect()
{
	// ERROR and WARNING lines go to logs/plugins/mysql.log. Use ALL while you debug a query.
	mysql_log(ERROR | WARNING);

	// Two handles with the same host, user and database: allow it, otherwise the second
	// mysql_connect would return the first handle.
	mysql_global_options(DUPLICATE_CONNECTIONS, true);

	// A query that takes 250 ms or more logs a WARNING with the script line that sent it (section 15).
	mysql_global_options(SLOW_QUERY_MS, 250);

	// mysql_query fails with error 2013 after 5 seconds instead of keeping the server frozen, and its errors
	// go to OnQueryError as well (both are off by default).
	mysql_global_options(SYNC_QUERY_TIMEOUT_MS, 5000);
	mysql_global_options(SYNC_QUERY_ERROR_CALLBACK, true);

	// 4 pool connections for mysql_pquery (section 8). The handle keeps its options after they are destroyed.
	new MySQLOpt:options = Db_CreateOptions(4, false);
	g_Db = mysql_connect(MYSQL_HOST, MYSQL_USER, MYSQL_PASSWORD, MYSQL_DATABASE, options);
	mysql_destroy_options(options);

	// A handle is returned even when the connection fails: always check mysql_errno.
	if (g_Db == MYSQL_INVALID_HANDLE || mysql_errno(g_Db) != 0)
	{
		new error[128];
		mysql_error(error, sizeof(error), g_Db);
		printf("[Examples] could not connect to MySQL (error %d): %s", mysql_errno(g_Db), error);
		return false;
	}

	// The charset of the text the script sends. Player names have only ASCII characters, so utf8mb4 works here; for
	// chat text with accents use latin1, cp1251... (docs/faq.md, question 34). Set it before the first query.
	mysql_set_charset("utf8mb4", g_Db);

	new charset[32], status[256];
	mysql_get_charset(charset, sizeof(charset), g_Db);
	mysql_stat(status, sizeof(status), g_Db);
	printf("[Examples] connected: handle %d, charset %s", _:g_Db, charset);
	printf("[Examples] server status: %s", status);

	// The report handle: no pool, several statements allowed in one query (section 10).
	options = Db_CreateOptions(0, true);
	g_LogDb = mysql_connect(MYSQL_HOST, MYSQL_USER, MYSQL_PASSWORD, MYSQL_DATABASE, options);
	mysql_destroy_options(options);
	if (mysql_errno(g_LogDb) != 0)
	{
		printf("[Examples] the report connection failed (error %d)", mysql_errno(g_LogDb));
		return false;
	}
	mysql_set_charset("utf8mb4", g_LogDb);
	return true;
}

// Not called by this gamemode: the same connection from mysql.ini, next to server.cfg/config.json.
//
//     hostname = 127.0.0.1
//     username = testuser
//     password = "p#ss;word"     ; quotes keep # and ; as part of the value
//     database = samp_test
//     server_port = 3306
//     pool_size = 4
stock MySQL:Db_ConnectFromIni()
{
	return mysql_connect_file("mysql.ini");
}

// Not called by this gamemode: options for an encrypted (TLS) connection. See docs/tls.md.
stock MySQLOpt:Db_CreateTlsOptions()
{
	new MySQLOpt:options = mysql_init_options();
	mysql_set_option(options, SSL_ENABLE, true);
	mysql_set_option(options, SSL_CA_FILE, "tls_certs/ca.pem");
	mysql_set_option(options, SSL_CERT_FILE, "tls_certs/client-cert.pem");
	mysql_set_option(options, SSL_KEY_FILE, "tls_certs/client-key.pem");
	mysql_set_option(options, SSL_CA_PATH, "tls_certs");
	mysql_set_option(options, SSL_CIPHER, ""); // empty: the best one that both sides have
	return options;
}

// -----------------------------------------------------------------------------
// 2. Database schema from a .sql file (mysql_query_file)
// -----------------------------------------------------------------------------

// In a real server you ship the .sql files in scriptfiles/. This example writes them itself,
// so it runs without extra files.
File_WriteLines(const file_name[], const lines[][], count)
{
	new File:file = fopen(file_name, io_write);
	if (!file)
	{
		printf("[Examples] could not write scriptfiles/%s", file_name);
		return 0;
	}
	for (new i = 0; i < count; i++)
	{
		fwrite(file, lines[i]);
		fwrite(file, "\n");
	}
	fclose(file);
	return 1;
}

bool:Db_CreateSchema()
{
	new const schema[][] =
	{
		"CREATE TABLE IF NOT EXISTS ex_players (",
		"  id INT NOT NULL AUTO_INCREMENT PRIMARY KEY,",
		"  name VARCHAR(24) NOT NULL,",
		"  score INT NOT NULL DEFAULT 0,",
		"  money INT NOT NULL DEFAULT 0,",
		"  health FLOAT NOT NULL DEFAULT 100,",
		"  is_vip TINYINT(1) NOT NULL DEFAULT 0,",
		"  logins INT NOT NULL DEFAULT 0,",
		"  last_login DATETIME NULL DEFAULT NULL,",
		"  UNIQUE KEY uq_name (name)",
		") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;",
		"",
		"CREATE TABLE IF NOT EXISTS ex_transfers (",
		"  id INT NOT NULL AUTO_INCREMENT PRIMARY KEY,",
		"  from_id INT NOT NULL,",
		"  to_id INT NOT NULL,",
		"  amount INT NOT NULL,",
		"  created_at TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP",
		") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;"
	};
	if (!File_WriteLines("ex_schema.sql", schema, sizeof(schema)))
	{
		return false;
	}

	// Runs every statement now, in order, and stops at the first one that fails.
	// Without a cache (the default) it returns 0, so the result is checked with mysql_errno.
	mysql_query_file(g_Db, "ex_schema.sql");
	if (mysql_errno(g_Db) != 0)
	{
		new error[128];
		mysql_error(error, sizeof(error), g_Db);
		printf("[Examples] schema failed (error %d): %s", mysql_errno(g_Db), error);
		return false;
	}
	Notify(DEMO_SLOT, "tables ex_players and ex_transfers are ready");
	return true;
}

// -----------------------------------------------------------------------------
// 3. Startup checks with a synchronous query (mysql_query)
// -----------------------------------------------------------------------------

// The server waits for mysql_query: fine at startup, avoid it while players are playing.
Db_PrintServerInfo()
{
	new Cache:result = mysql_query(g_Db, "SELECT VERSION() AS version, DATABASE() AS db, NOW() AS now");
	if (result == MYSQL_INVALID_CACHE)
	{
		return;
	}
	new version[64], database[64], now[24];
	cache_get_value_name(0, "version", version);
	cache_get_value_name(0, "db", database);
	cache_get_value_index(0, 2, now);
	printf("[Examples] database server %s, database %s, time %s", version, database, now);

	// A cache returned by mysql_query is not deleted automatically.
	cache_delete(result);
	Demo_Finished("synchronous query");
}

// -----------------------------------------------------------------------------
// 4. Seed data from a .sql file in the background (mysql_tquery_file)
// -----------------------------------------------------------------------------

Db_SeedData()
{
	// INSERT IGNORE skips names that already exist (each skipped row adds a warning),
	// so the seed can run every time the server starts.
	new const seed[][] =
	{
		"INSERT IGNORE INTO ex_players (name, score, money, health, is_vip) VALUES ('Alice', 120, 2500, 100.0, 1);",
		"INSERT IGNORE INTO ex_players (name, score, money, health, is_vip) VALUES ('Bob', 95, 1800, 87.5, 0);",
		"INSERT IGNORE INTO ex_players (name, score, money, health, is_vip) VALUES ('Carol', 150, 900, 64.25, 0);",
		"SELECT COUNT(*) AS total FROM ex_players;"
	};
	if (!File_WriteLines("ex_seed.sql", seed, sizeof(seed)))
	{
		return;
	}
	mysql_tquery_file(g_Db, "ex_seed.sql", "OnSeedLoaded");
}

forward OnSeedLoaded();
public OnSeedLoaded()
{
	// One result per statement of the file: 3 INSERTs and 1 SELECT.
	new results = cache_num_results();
	for (new i = 0; i < results; i++)
	{
		cache_set_result(i);
		if (cache_num_fields() == 0)
		{
			printf("[Examples] seed statement %d: %d row(s) added, %d warning(s)", i + 1, cache_affected_rows(), cache_warning_count());
		}
		else
		{
			new total;
			cache_get_value_name_int(0, "total", total);
			printf("[Examples] seed statement %d: ex_players has %d rows", i + 1, total);
		}
	}
	Demo_Finished("SQL file in the background");

	// The tables have data now: start the queries that read them.
	Leaderboard_Load(DEMO_SLOT);
	Demo_Parallel();
	Demo_Transfer("Alice", "Bob", 25);
	return 1;
}

// -----------------------------------------------------------------------------
// 5. Safe input: mysql_escape_string and mysql_format with %e
// -----------------------------------------------------------------------------

Demo_SafeInput()
{
	// Text typed by a player must never be put in a query as it is.
	new const typed[] = "O'Reilly";

	new escaped[48];
	mysql_escape_string(typed, escaped, sizeof(escaped), g_Db);
	printf("[Examples] %s escaped for SQL: %s", typed, escaped);

	// %e does the same inside mysql_format. ON DUPLICATE KEY UPDATE turns a second run into an
	// update, and id = LAST_INSERT_ID(id) makes cache_insert_id return the id in both cases.
	new query[256];
	mysql_format(g_Db, query, sizeof(query),
		"INSERT INTO ex_players (name, score, health) VALUES ('%e', %d, %.2f) ON DUPLICATE KEY UPDATE id = LAST_INSERT_ID(id), score = score + 1",
		typed, 10, 100.0);
	mysql_tquery(g_Db, query, "OnSafeInsert", "s", typed);
}

forward OnSafeInsert(const name[]);
public OnSafeInsert(const name[])
{
	// cache_affected_rows: 1 = inserted, 2 = updated an existing row.
	new what[24];
	if (cache_affected_rows() == 1)
	{
		format(what, sizeof(what), "new row");
	}
	else
	{
		format(what, sizeof(what), "existing row updated");
	}
	printf("[Examples] %s saved with id %d (%s)", name, cache_insert_id(), what);
	Demo_Finished("escaping and mysql_format");
	return 1;
}

// -----------------------------------------------------------------------------
// 6. Reading a result: rows, fields, types, values, NULL, query information
// -----------------------------------------------------------------------------

Leaderboard_Load(playerid)
{
	mysql_tquery(g_Db,
		"SELECT id, name, score, health, is_vip, last_login FROM ex_players ORDER BY score DESC, id ASC LIMIT 5",
		"OnLeaderboardLoaded", "d", playerid);
}

forward OnLeaderboardLoaded(playerid);
public OnLeaderboardLoaded(playerid)
{
	// Keep this result for /top (section 7). The callback's own copy is deleted when it returns.
	if (cache_is_valid(g_TopCache))
	{
		cache_delete(g_TopCache);
	}
	g_TopCache = cache_save();
	g_TopLoadedAt = GetTickCount();

	if (playerid == DEMO_SLOT)
	{
		Leaderboard_Print();
		Demo_Finished("reading a result");
	}
	Top_Show(playerid);
	return 1;
}

Leaderboard_Print()
{
	new rows, fields;
	cache_get_row_count(rows);
	cache_get_field_count(fields);

	new query[160];
	cache_get_query_string(query);
	printf("[Examples] \"%s\": %d rows, %d fields, %d us", query, rows, fields, cache_get_query_exec_time(MICROSECONDS));

	for (new f = 0; f < fields; f++)
	{
		new field_name[32];
		cache_get_field_name(f, field_name);
		printf("[Examples]   field %d: %s (type %d)", f, field_name, _:cache_get_field_type(f));
	}

	for (new r = 0; r < rows; r++)
	{
		new id, name[MAX_PLAYER_NAME], score, Float:health, bool:vip, bool:never_logged;

		// By column index...
		cache_get_value_index_int(r, 0, id);
		cache_get_value_index(r, 1, name);
		// ...or by column name.
		cache_get_value_name_int(r, "score", score);
		cache_get_value_name_float(r, "health", health);
		cache_get_value_name_bool(r, "is_vip", vip);

		// An integer read of a NULL field fails: check NULL first.
		cache_is_value_name_null(r, "last_login", never_logged);
		new last_login[24] = "never";
		if (!never_logged)
		{
			cache_get_value_name(r, "last_login", last_login);
		}
		printf("[Examples]   #%d %s (id %d): score %d, health %.1f, VIP %d, last login %s", r + 1, name, id, score, health, vip, last_login);
	}

	// The same column can be read by index or by name: both give the same value.
	if (rows > 0)
	{
		new Float:health_by_index, Float:health_by_name, bool:vip_by_index, bool:vip_by_name, bool:null_by_index, bool:null_by_name;
		cache_get_value_index_float(0, 3, health_by_index);
		cache_get_value_name_float(0, "health", health_by_name);
		cache_get_value_index_bool(0, 4, vip_by_index);
		cache_get_value_name_bool(0, "is_vip", vip_by_name);
		cache_is_value_index_null(0, 5, null_by_index);
		cache_is_value_name_null(0, "last_login", null_by_name);
		if (health_by_index == health_by_name && vip_by_index == vip_by_name && null_by_index == null_by_name)
		{
			print("[Examples]   row 1 read by index and by name: same values");
		}
		else
		{
			print("[Examples]   row 1 read by index and by name: different values");
		}
	}
}

// -----------------------------------------------------------------------------
// 7. Saved caches: keep a result after its callback (/top command)
// -----------------------------------------------------------------------------

Top_Show(playerid)
{
	if (playerid != DEMO_SLOT && !IsPlayerConnected(playerid))
	{
		return;
	}
	if (!cache_is_valid(g_TopCache))
	{
		Notify(playerid, "The leaderboard is not loaded yet.");
		return;
	}

	cache_set_active(g_TopCache);
	new rows = cache_num_rows(), line[96];
	for (new r = 0; r < rows; r++)
	{
		new name[MAX_PLAYER_NAME], score, Float:health, bool:vip, bool:never_logged;

		// The macros pick the native from the second argument: a string calls cache_get_value_name*,
		// a number calls cache_get_value_index*.
		cache_get_value(r, "name", name);
		cache_get_value_int(r, "score", score);
		cache_get_value_float(r, 3, health);
		cache_get_value_bool(r, "is_vip", vip);
		cache_is_value_null(r, "last_login", never_logged);
		format(line, sizeof(line), "Top %d: %s - %d points, health %.0f", r + 1, name, score, health);
		if (vip)
		{
			strcat(line, " (VIP)");
		}
		if (never_logged)
		{
			strcat(line, " (never logged in)");
		}
		Notify(playerid, line);
	}

	// Leave no cache active, so the next native call cannot read this one by mistake.
	cache_unset_active();
	if (!cache_is_any_active())
	{
		Demo_FinishedOnce(playerid, "saved cache");
	}
}

Demo_FinishedOnce(playerid, const example[])
{
	static bool:done;
	if (playerid == DEMO_SLOT && !done)
	{
		done = true;
		Demo_Finished(example);
	}
}

// -----------------------------------------------------------------------------
// 8. Independent queries in parallel (mysql_pquery)
// -----------------------------------------------------------------------------

// mysql_pquery spreads queries over the POOL_SIZE connections: they finish in any order.
// Use it for queries that do not depend on each other; never for a transaction.
Demo_Parallel()
{
	g_ParallelLeft = 3;
	mysql_pquery(g_Db, "SELECT COUNT(*) FROM ex_players", "OnParallelCount", "s", "players");
	mysql_pquery(g_Db, "SELECT COUNT(*) FROM ex_players WHERE is_vip = 1", "OnParallelCount", "s", "VIP players");
	mysql_pquery(g_Db, "SELECT COUNT(*) FROM ex_transfers", "OnParallelCount", "s", "transfers");
	printf("[Examples] queries still waiting on the gameplay handle: %d", mysql_unprocessed_queries(g_Db));
}

forward OnParallelCount(const what[]);
public OnParallelCount(const what[])
{
	new count;
	cache_get_value_index_int(0, 0, count);
	printf("[Examples] parallel count of %s: %d", what, count);
	if (--g_ParallelLeft == 0)
	{
		Demo_Finished("parallel queries");
	}
	return 1;
}

// -----------------------------------------------------------------------------
// 9. A transaction with ordered queries (mysql_tquery)
// -----------------------------------------------------------------------------

// mysql_tquery runs the queries of a handle one after another, in the order they were sent,
// on the same connection: that is what a transaction needs. This is the R41-4 way; section 14 does the
// same with an automatic ROLLBACK and a callback that says whether it was saved.
Demo_Transfer(const from_name[], const to_name[], amount)
{
	new query[256];
	mysql_tquery(g_Db, "START TRANSACTION");

	mysql_format(g_Db, query, sizeof(query),
		"UPDATE ex_players SET money = money - %d WHERE name = '%e' AND money >= %d", amount, from_name, amount);
	mysql_tquery(g_Db, query);

	// When the payer did not have the money, the next two queries change nothing. A user variable exists only
	// on the connection that created it, and mysql_tquery always uses the same one.
	mysql_tquery(g_Db, "SET @paid = ROW_COUNT()");

	mysql_format(g_Db, query, sizeof(query),
		"UPDATE ex_players SET money = money + %d WHERE name = '%e' AND @paid > 0", amount, to_name);
	mysql_tquery(g_Db, query);

	mysql_format(g_Db, query, sizeof(query),
		"INSERT INTO ex_transfers (from_id, to_id, amount) SELECT a.id, b.id, %d FROM ex_players a, ex_players b WHERE a.name = '%e' AND b.name = '%e' AND @paid > 0",
		amount, from_name, to_name);
	mysql_tquery(g_Db, query, "OnTransferLogged", "ssd", from_name, to_name, amount);

	mysql_tquery(g_Db, "COMMIT", "OnTransferCommitted");
}

forward OnTransferLogged(const from_name[], const to_name[], amount);
public OnTransferLogged(const from_name[], const to_name[], amount)
{
	if (cache_affected_rows() == 0)
	{
		printf("[Examples] %s does not have $%d: nothing was transferred", from_name, amount);
		return 1;
	}
	printf("[Examples] transfer #%d: %s paid %d to %s", cache_insert_id(), from_name, amount, to_name);
	return 1;
}

forward OnTransferCommitted();
public OnTransferCommitted()
{
	Demo_Finished("transaction");
	Demo_Report();
	return 1;
}

// -----------------------------------------------------------------------------
// 10. Several statements in one query (MULTI_STATEMENTS)
// -----------------------------------------------------------------------------

// g_LogDb was created with MULTI_STATEMENTS: one query, two results.
Demo_Report()
{
	mysql_tquery(g_LogDb,
		"SELECT COUNT(*), SUM(money) FROM ex_players; SELECT COUNT(*), COALESCE(SUM(amount), 0) FROM ex_transfers",
		"OnReportLoaded");
}

forward OnReportLoaded();
public OnReportLoaded()
{
	new results, players, money, transfers, moved;
	cache_get_result_count(results);

	cache_set_result(0);
	cache_get_value_index_int(0, 0, players);
	cache_get_value_index_int(0, 1, money);

	cache_set_result(1);
	cache_get_value_index_int(0, 0, transfers);
	cache_get_value_index_int(0, 1, moved);

	printf("[Examples] report (%d results): %d players with $%d, %d transfers moved $%d", results, players, money, transfers, moved);
	Demo_Finished("several statements in one query");
	return 1;
}

// -----------------------------------------------------------------------------
// 11. Player accounts with the ORM: load, register, log in, save
// -----------------------------------------------------------------------------

// The ORM links variables to the columns of one row and writes the SQL itself.
Account_Load(playerid, const name[])
{
	g_RaceCheck[playerid]++;

	g_Account[playerid][aId] = 0;
	g_Account[playerid][aMoney] = 0;
	g_Account[playerid][aScore] = 0;
	g_Account[playerid][aHealth] = 100.0;
	g_Account[playerid][aLogins] = 0;
	g_Account[playerid][aLoggedIn] = false;
	format(g_Account[playerid][aName], MAX_PLAYER_NAME, "%s", name);

	new ORM:orm = orm_create("ex_players", g_Db);
	orm_addvar_int(orm, g_Account[playerid][aId], "id");
	orm_addvar_string(orm, g_Account[playerid][aName], MAX_PLAYER_NAME, "name");
	orm_addvar_int(orm, g_Account[playerid][aMoney], "money");
	orm_addvar_int(orm, g_Account[playerid][aScore], "score");
	orm_addvar_float(orm, g_Account[playerid][aHealth], "health");
	orm_addvar_int(orm, g_Account[playerid][aLogins], "logins");
	g_Account[playerid][aOrm] = orm;

	// Look the account up by name: SELECT ... WHERE `name` = '<name>' LIMIT 1
	orm_setkey(orm, "name");
	orm_load(orm, "OnAccountLoaded", "dd", playerid, g_RaceCheck[playerid]);
}

forward OnAccountLoaded(playerid, race_check);
public OnAccountLoaded(playerid, race_check)
{
	if (race_check != g_RaceCheck[playerid])
	{
		return 1; // the player left before the answer arrived
	}

	new ORM:orm = g_Account[playerid][aOrm];
	new E_ORM_ERROR:result = orm_errno(orm);

	// From now on the row is found by its id: UPDATE ... WHERE `id` = <id>
	orm_setkey(orm, "id");

	if (result == ERROR_NO_DATA)
	{
		// New player: orm_insert writes the new AUTO_INCREMENT id into g_Account[playerid][aId].
		g_Account[playerid][aMoney] = 500;
		g_Account[playerid][aLogins] = 1;
		orm_insert(orm, "OnAccountReady", "ddd", playerid, race_check, true);
	}
	else
	{
		// Known player: the variables already hold the saved values.
		g_Account[playerid][aLogins]++;
		orm_update(orm, "OnAccountReady", "ddd", playerid, race_check, false);
	}
	return 1;
}

forward OnAccountReady(playerid, race_check, bool:registered);
public OnAccountReady(playerid, race_check, bool:registered)
{
	if (race_check != g_RaceCheck[playerid])
	{
		return 1;
	}
	g_Account[playerid][aLoggedIn] = true;

	new query[96], message[128];
	mysql_format(g_Db, query, sizeof(query), "UPDATE ex_players SET last_login = NOW() WHERE id = %d", g_Account[playerid][aId]);
	mysql_tquery(g_Db, query);

	if (registered)
	{
		format(message, sizeof(message), "Welcome, %s: account %d created with $%d.",
			g_Account[playerid][aName], g_Account[playerid][aId], g_Account[playerid][aMoney]);
	}
	else
	{
		format(message, sizeof(message), "Welcome back, %s: account %d, login %d, $%d.",
			g_Account[playerid][aName], g_Account[playerid][aId], g_Account[playerid][aLogins], g_Account[playerid][aMoney]);
	}
	Notify(playerid, message);

	if (playerid == DEMO_SLOT)
	{
		// The demo player "leaves" at once: save, then check what reached the database.
		g_Account[playerid][aMoney] += 75;
		Account_Unload(playerid);
		Demo_CheckSavedAccount();
	}
	return 1;
}

Account_Unload(playerid)
{
	g_RaceCheck[playerid]++;
	new ORM:orm = g_Account[playerid][aOrm];
	if (orm == MYSQL_INVALID_ORM)
	{
		return;
	}
	if (g_Account[playerid][aLoggedIn])
	{
		// The key (id) is not 0, so orm_save runs an UPDATE. The SQL is built now, with the current values.
		orm_save(orm);
	}
	// Reset the variables and free the ORM; the UPDATE above is already queued.
	orm_clear_vars(orm);
	orm_destroy(orm);
	g_Account[playerid][aOrm] = MYSQL_INVALID_ORM;
	g_Account[playerid][aLoggedIn] = false;
}

Demo_CheckSavedAccount()
{
	// ORM queries run on the mysql_tquery thread, in order: this SELECT sees the saved row.
	mysql_tquery(g_Db, "SELECT money, logins FROM ex_players WHERE name = 'Demo_Player'", "OnDemoAccountChecked");
}

forward OnDemoAccountChecked();
public OnDemoAccountChecked()
{
	new money, logins;
	cache_get_value_name_int(0, "money", money);
	cache_get_value_name_int(0, "logins", logins);
	printf("[Examples] Demo_Player in the database: $%d, %d login(s)", money, logins);
	Demo_Finished("ORM accounts");

	Demo_OrmCache();
	return 1;
}

// -----------------------------------------------------------------------------
// 12. ORM with an existing result (orm_apply_cache), NULL, saving some columns, and orm_delete
// -----------------------------------------------------------------------------

enum E_TEMP_ROW
{
	tId,
	tName[MAX_PLAYER_NAME],
	tScore,
	Float:tHealth,
	tLastLogin[24]
};
new g_TempRow[E_TEMP_ROW];
new ORM:g_TempOrm = MYSQL_INVALID_ORM;

Demo_OrmCache()
{
	g_TempOrm = orm_create("ex_players", g_Db);
	orm_addvar_int(g_TempOrm, g_TempRow[tId], "id");
	orm_addvar_string(g_TempOrm, g_TempRow[tName], MAX_PLAYER_NAME, "name");
	orm_addvar_int(g_TempOrm, g_TempRow[tScore], "score");
	orm_addvar_float(g_TempOrm, g_TempRow[tHealth], "health");
	orm_addvar_string(g_TempOrm, g_TempRow[tLastLogin], 24, "last_login");
	orm_setkey(g_TempOrm, "id");

	// This column can be NULL: an empty text in tLastLogin is saved as NULL, and NULL is read as an empty text.
	// For a number, choose the value that means NULL: orm_setnull(orm, "clan_id", -1).
	orm_setnull(g_TempOrm, "last_login");

	// health is not needed here: remove it, so orm_insert and orm_select leave that column alone.
	orm_delvar(g_TempOrm, "health");

	format(g_TempRow[tName], MAX_PLAYER_NAME, "Temp_%d", random(100000));
	g_TempRow[tScore] = 1;
	g_TempRow[tLastLogin][0] = EOS;
	orm_insert(g_TempOrm, "OnTempInserted");
}

forward OnTempInserted();
public OnTempInserted()
{
	new query[96];
	mysql_format(g_Db, query, sizeof(query), "SELECT id, name, score, last_login FROM ex_players WHERE id = %d", g_TempRow[tId]);
	g_TempRow[tScore] = 0;
	mysql_tquery(g_Db, query, "OnTempSelected");
	return 1;
}

forward OnTempSelected();
public OnTempSelected()
{
	// Copy row 0 of this result into the ORM variables (columns are matched by name).
	orm_apply_cache(g_TempOrm, 0);
	printf("[Examples] row %d copied into the ORM variables: %s, score %d", g_TempRow[tId], g_TempRow[tName], g_TempRow[tScore]);

	// Read it again with orm_select, which is the same as orm_load.
	orm_select(g_TempOrm, "OnTempReloaded");
	return 1;
}

forward OnTempReloaded();
public OnTempReloaded()
{
	if (orm_errno(g_TempOrm) == ERROR_OK)
	{
		// Save only the score; the other columns keep what is in the database.
		g_TempRow[tScore] = 2;
		orm_update_columns(g_TempOrm, "score");
		orm_delete(g_TempOrm, "OnTempDeleted");
	}
	return 1;
}

forward OnTempDeleted();
public OnTempDeleted()
{
	printf("[Examples] temporary row %d deleted", g_TempRow[tId]);
	orm_destroy(g_TempOrm);
	g_TempOrm = MYSQL_INVALID_ORM;
	Demo_Finished("ORM with an existing result");

	Demo_Statement();
	return 1;
}

// -----------------------------------------------------------------------------
// 13. Statements with ? parameters, and natives that return the value they read
// -----------------------------------------------------------------------------

// Called once at startup. The plugin escapes and quotes the values: no %e, no quotes, no query array.
Statements_Create()
{
	// A long query is easier to read in a .sql file than in the script.
	new const find[][] =
	{
		"-- Best players: lowest score, name to leave out, number of rows",
		"SELECT id, name, money, health, is_vip, last_login",
		"FROM ex_players",
		"WHERE score >= ? AND name <> ?",
		"ORDER BY score DESC",
		"LIMIT ?"
	};
	File_WriteLines("ex_find.sql", find, sizeof(find));
	g_FindStmt = mysql_stmt_create_file(g_Db, "ex_find.sql");

	g_MoneyStmt = mysql_stmt_create(g_Db, "UPDATE ex_players SET money = money + ? WHERE name = ?");
}

Demo_Statement()
{
	// One letter per "?": d = integer, s = string (also f = float, b = bool, u = unsigned, n = NULL).
	mysql_stmt_bind(g_FindStmt, "dsd", 50, "O'Reilly", 3);
	mysql_stmt_tquery(g_FindStmt, "OnPlayersFound", "d", 50);
}

forward OnPlayersFound(min_score);
public OnPlayersFound(min_score)
{
	new rows = cache_get_rows();
	printf("[Examples] %d player(s) with %d points or more:", rows, min_score);
	for (new r = 0; r < rows; r++)
	{
		// The value is the return value. NULL gives the default, here "never".
		new name[MAX_PLAYER_NAME], last_login[24];
		if (cache_get_string_length(r, "name") >= sizeof(name))
		{
			continue; // longer than the array: the text would be cut
		}
		cache_get_string(r, "name", name);
		cache_get_string(r, "last_login", last_login, sizeof(last_login), "never");
		printf("[Examples]   %s: $%d, health %.1f, VIP %d, last login %s", name,
			cache_get_int(r, "money"), cache_get_float(r, "health", 100.0), cache_get_bool(r, "is_vip"), last_login);
	}
	if (rows > 0 && cache_is_null(0, "last_login"))
	{
		print("[Examples]   the first one never logged in");
	}

	// The same statement with other values, and one that is used only once. mysql_stmt_query waits
	// for the answer like mysql_query; mysql_stmt_pquery runs in the pool like mysql_pquery.
	new MySQLStmt:count = mysql_stmt_create(g_Db, "SELECT COUNT(*) AS total FROM ex_players WHERE health > ?");
	mysql_stmt_bind(count, "f", 50.0);
	new Cache:result = mysql_stmt_query(count);
	printf("[Examples] %d player(s) with more than 50.0 health", cache_get_int(0, "total", 0, result));
	cache_delete(result);

	mysql_stmt_bind(count, "f", 99.5);
	mysql_stmt_pquery(count, "OnHealthyCounted");
	mysql_stmt_destroy(count); // the query above was already sent
	return 1;
}

forward OnHealthyCounted();
public OnHealthyCounted()
{
	printf("[Examples] %d player(s) with more than 99.5 health", cache_get_int(0, "total"));
	Demo_Finished("statements with parameters");

	Demo_Purchase("Alice", "Carol", 10);
	return 1;
}

// -----------------------------------------------------------------------------
// 14. A transaction that is saved completely or not at all (mysql_transaction_*)
// -----------------------------------------------------------------------------

// The buyer pays, the seller receives and the sale is written down: all three, or none of them.
// An UPDATE that finds no row is not an error, so check the money of the buyer before calling this.
Demo_Purchase(const buyer[], const seller[], price)
{
	new MySQLTransaction:sale = mysql_transaction_create(g_Db);

	mysql_stmt_bind(g_MoneyStmt, "ds", -price, buyer);
	mysql_transaction_add_stmt(sale, g_MoneyStmt);

	mysql_stmt_bind(g_MoneyStmt, "ds", price, seller);
	mysql_transaction_add_stmt(sale, g_MoneyStmt);

	// Queries built with mysql_format work too.
	new query[256];
	mysql_format(g_Db, query, sizeof(query),
		"INSERT INTO ex_transfers (from_id, to_id, amount) SELECT a.id, b.id, %d FROM ex_players a, ex_players b WHERE a.name = '%e' AND b.name = '%e'",
		price, buyer, seller);
	mysql_transaction_add(sale, query);

	if (price <= 0)
	{
		// Nothing was sent yet: giving up here costs nothing.
		mysql_transaction_destroy(sale);
		return;
	}
	mysql_transaction_commit(sale, "OnPurchaseFinished", "ssd", buyer, seller, price);
}

// Called in both cases. When a query fails, OnQueryError is called first and nothing was saved.
forward OnPurchaseFinished(bool:success, const buyer[], const seller[], price);
public OnPurchaseFinished(bool:success, const buyer[], const seller[], price)
{
	if (!success)
	{
		printf("[Examples] %s could not buy from %s: nothing was charged", buyer, seller);
		return 1;
	}
	// One result per query of the transaction: the third one is the INSERT.
	cache_set_result(2);
	printf("[Examples] %s paid $%d to %s: sale #%d", buyer, price, seller, cache_insert_id());
	Demo_Finished("all-or-nothing transaction");

	Demo_Diagnostics();
	return 1;
}

// -----------------------------------------------------------------------------
// 15. Connection state, slow queries and statistics
// -----------------------------------------------------------------------------

// Called when the database goes away and when it comes back.
public OnMySQLConnectionChange(MySQL:handle, bool:connected)
{
	if (handle != g_Db)
	{
		return 1;
	}
	if (connected)
	{
		SendClientMessageToAll(COLOR_INFO, "The database is back. Your progress is being saved again.");
	}
	else
	{
		SendClientMessageToAll(COLOR_INFO, "The database is offline. Please wait before trading.");
	}
	return 1;
}

Demo_Diagnostics()
{
	if (!mysql_is_connected(g_Db))
	{
		return;
	}
	printf("[Examples] %d queries, %d error(s), %d reconnect(s)",
		mysql_get_statistic(MYSQL_STAT_QUERIES, g_Db), mysql_get_statistic(MYSQL_STAT_ERRORS, g_Db),
		mysql_get_statistic(MYSQL_STAT_RECONNECTS, g_Db));
	printf("[Examples] query time: average %d us, slowest %d us; the server waited %d ms for the database",
		mysql_get_statistic(MYSQL_STAT_AVERAGE_US, g_Db), mysql_get_statistic(MYSQL_STAT_MAX_US, g_Db),
		mysql_get_statistic(MYSQL_STAT_SERVER_WAIT_MS, g_Db));
	Demo_Finished("connection state and statistics");
}

// -----------------------------------------------------------------------------
// Startup demo and server callbacks
// -----------------------------------------------------------------------------

Demo_Run()
{
	Demo_Finished("connection");
	Demo_Finished("schema from a .sql file");
	Db_PrintServerInfo();
	Db_SeedData();
	Demo_SafeInput();
	Account_Load(DEMO_SLOT, "Demo_Player");
}

public OnGameModeInit()
{
	SetGameModeText("MySQL-Plus Examples");
	printf("[Examples] SA-MP-MySQL-Plus %s examples", MYSQL_PLUS_VERSION_STRING);
	if (!Db_Connect() || !Db_CreateSchema())
	{
		return 1;
	}
	Statements_Create();
	Demo_Run();
	return 1;
}

public OnGameModeExit()
{
	for (new i = 0; i <= MAX_PLAYERS; i++)
	{
		Account_Unload(i);
	}
	if (cache_is_valid(g_TopCache))
	{
		cache_delete(g_TopCache);
		g_TopCache = MYSQL_INVALID_CACHE;
	}
	// Statements do not need mysql_stmt_destroy here: they go away with the script that created them.
	// mysql_close waits for the queries already sent (the account saves above), for at most 10 seconds.
	mysql_close(g_LogDb);
	mysql_close(g_Db);
	return 1;
}

public OnPlayerConnect(playerid)
{
	new name[MAX_PLAYER_NAME];
	GetPlayerName(playerid, name, sizeof(name));
	Account_Load(playerid, name);
	return 1;
}

public OnPlayerDisconnect(playerid, reason)
{
	#pragma unused reason
	Account_Unload(playerid);
	return 1;
}

public OnPlayerCommandText(playerid, cmdtext[])
{
	if (!strcmp(cmdtext, "/top", true))
	{
		// Shows the saved result; asks the database again only when it is older than one minute.
		if (cache_is_valid(g_TopCache) && GetTickCount() - g_TopLoadedAt < 60000)
		{
			Top_Show(playerid);
		}
		else
		{
			Leaderboard_Load(playerid);
		}
		return 1;
	}
	return 0;
}

// Called for every query that fails in the background: mysql_tquery, mysql_pquery, mysql_stmt_tquery,
// mysql_stmt_pquery, mysql_transaction_commit, mysql_tquery_file and ORM.
// mysql_query, mysql_stmt_query and mysql_query_file call it because of SYNC_QUERY_ERROR_CALLBACK (Db_Connect).
public OnQueryError(errorid, const error[], const callback[], const query[], MySQL:handle)
{
	printf("[Examples] query error %d on handle %d (callback \"%s\"): %s", errorid, _:handle, callback, error);
	printf("[Examples] query: %s", query);

	if (errorid == CR_SERVER_GONE_ERROR || errorid == CR_SERVER_LOST || errorid == CR_SERVER_LOST_EXTENDED)
	{
		// The connection dropped; with AUTO_RECONNECT the plugin reconnects by itself.
		print("[Examples] the database connection was lost, the plugin is reconnecting");
	}
	return 1;
}

main()
{
}
