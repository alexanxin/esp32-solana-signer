// Runs on your computer, no board needed:  pio test -e native
#include <string.h>
#include <unity.h>

#include "portfolio.h"

// Trimmed public-RPC answers (the real ones repeat owner, program, rent... per account).
static const char* kBalance = R"({"jsonrpc":"2.0","result":{"context":{"slot":1},"value":6120000000},"id":1})";
static const char* kTokens = R"({"jsonrpc":"2.0","id":2,"result":{"context":{"slot":1},"value":[
  {"pubkey":"Acc1","account":{"lamports":2039280,"owner":"TokenkegQfeZyiNwAJbNbGKPFXCWuBvf9Ss623VQ5DA",
   "data":{"program":"spl-token","parsed":{"type":"account","info":{
     "isNative":false,"mint":"JUPyiwrYJFskUPiHa7hkeR8VUtAeFoSYbKedZNsDvCN","owner":"me","state":"initialized",
     "tokenAmount":{"amount":"210000000","decimals":6,"uiAmount":210.0,"uiAmountString":"210"}}},"space":165}}},
  {"pubkey":"Acc2","account":{"data":{"parsed":{"info":{
     "mint":"EPjFWdd5AufqSSqeM2qN1xzybapC8G4wEGGkZwyTDt1v",
     "tokenAmount":{"amount":"250000000","decimals":6}}}}}},
  {"pubkey":"Acc3","account":{"data":{"parsed":{"info":{
     "mint":"Spam1111111111111111111111111111111111111111",
     "tokenAmount":{"amount":"1000000000000","decimals":6}}}}}},
  {"pubkey":"Acc4","account":{"data":{"parsed":{"info":{
     "mint":"Empty111111111111111111111111111111111111111",
     "tokenAmount":{"amount":"0","decimals":6}}}}}}
]}})";
// Jupiter Price API v3 answers, trimmed (the real ones add liquidity, blockId, decimals...).
// SOL is priced by wrapped SOL's mint.
static const char* kSolPrice = R"({
  "So11111111111111111111111111111111111111112":{"usdPrice":142.31,"priceChange24h":1.8}})";
static const char* kTokenPrices = R"({
  "So11111111111111111111111111111111111111112":{"usdPrice":142.31,"priceChange24h":1.8},
  "JUPyiwrYJFskUPiHa7hkeR8VUtAeFoSYbKedZNsDvCN":{"usdPrice":0.66,"priceChange24h":-0.9},
  "EPjFWdd5AufqSSqeM2qN1xzybapC8G4wEGGkZwyTDt1v":{"usdPrice":1.0,"priceChange24h":0.0}})";

static void build(bool mainnet, Portfolio* p) {
  JsonDocument doc;
  TEST_ASSERT_FALSE(deserializeJson(doc, kBalance));
  TEST_ASSERT_TRUE(portfolioStart(doc["result"], p));

  JsonDocument filter;
  tokenAccountsFilter(filter);
  TEST_ASSERT_FALSE(deserializeJson(doc, kTokens, DeserializationOption::Filter(filter)));
  TEST_ASSERT_TRUE(portfolioAddTokens(doc["result"], p));

  // On devnet Jupiter knows none of the token mints, so only SOL comes back.
  TEST_ASSERT_FALSE(deserializeJson(doc, mainnet ? kTokenPrices : kSolPrice));
  portfolioApplyPrices(doc.as<JsonVariantConst>(), p);
  portfolioFinish(p, mainnet);
}

void test_mainnet_hides_unpriced_and_sorts_by_value() {
  Portfolio p;
  build(true, &p);
  TEST_ASSERT_EQUAL(3, p.count);  // SOL, USDC, JUP; the spam token is hidden, the empty skipped
  TEST_ASSERT_EQUAL(1, p.hidden);
  TEST_ASSERT_EQUAL_STRING("SOL", p.items[0].symbol);
  TEST_ASSERT_EQUAL_STRING("USDC", p.items[1].symbol);
  TEST_ASSERT_EQUAL_STRING("JUP", p.items[2].symbol);
  TEST_ASSERT_DOUBLE_WITHIN(1e-9, 6.12, p.items[0].amount);
  TEST_ASSERT_DOUBLE_WITHIN(1e-9, 210.0, p.items[2].amount);
  TEST_ASSERT_TRUE(p.anyPriced);
  TEST_ASSERT_DOUBLE_WITHIN(0.01, 6.12 * 142.31 + 250 + 138.6, p.totalUsd);
  // yesterday: SOL was 1.8% cheaper, JUP 0.9% dearer, USDC the same
  double then = 6.12 * 142.31 / 1.018 + 250 + 138.6 / 0.991;
  TEST_ASSERT_DOUBLE_WITHIN(0.01, then, p.totalUsd24hAgo);
  TEST_ASSERT_TRUE(p.items[2].hasChange);
  TEST_ASSERT_FLOAT_WITHIN(1e-4, -0.9f, p.items[2].change24h);
}

void test_devnet_keeps_unpriced_tokens_after_sol() {
  Portfolio p;
  build(false, &p);
  TEST_ASSERT_EQUAL(4, p.count);
  TEST_ASSERT_EQUAL(0, p.hidden);
  TEST_ASSERT_EQUAL_STRING("SOL", p.items[0].symbol);  // the only priced one
  TEST_ASSERT_EQUAL_STRING("Spam...", p.items[1].symbol);  // biggest amount next
  TEST_ASSERT_FALSE(p.items[1].priced);
  TEST_ASSERT_DOUBLE_WITHIN(0.01, 6.12 * 142.31, p.totalUsd);
}

void test_same_mint_in_two_accounts_adds_up() {
  Portfolio p;
  JsonDocument doc;
  deserializeJson(doc, R"({"value":0})");
  portfolioStart(doc.as<JsonVariantConst>(), &p);
  deserializeJson(doc, R"({"value":[
    {"account":{"data":{"parsed":{"info":{"mint":"M1","tokenAmount":{"amount":"5","decimals":0}}}}}},
    {"account":{"data":{"parsed":{"info":{"mint":"M1","tokenAmount":{"amount":"7","decimals":0}}}}}}]})");
  portfolioAddTokens(doc.as<JsonVariantConst>(), &p);
  TEST_ASSERT_EQUAL(2, p.count);
  TEST_ASSERT_DOUBLE_WITHIN(1e-9, 12, p.items[1].amount);
}

void test_rejects_an_error_answer() {
  JsonDocument doc;
  deserializeJson(doc, R"({"error":{"code":-32602,"message":"bad request"}})");
  Portfolio p;
  TEST_ASSERT_FALSE(portfolioStart(doc["result"], &p));
  TEST_ASSERT_FALSE(portfolioAddTokens(doc["result"], &p));
}

void test_price_path() {
  Portfolio p;
  build(false, &p);
  char path[512];
  pricePath(p, path, sizeof path);
  TEST_ASSERT_EQUAL_STRING(
      "/price/v3?ids=So11111111111111111111111111111111111111112,"
      "cbbtcf3aa214zXHbiAZQwf4122FBYbraNdFqgw4iMij,7vfCXTUXx5WJV5JADk17DUJ4ksgau7utNKj4b963voxs,"
      "JUPyiwrYJFskUPiHa7hkeR8VUtAeFoSYbKedZNsDvCN,DezXAZ8z7PnrnRJjz3wXBoRgixCa6xjnB7YaB1pPB263,"
      "EKpQGSJtjMFqKZ9KQanSqYXRcF8fBopzLHYxdM65zcjm,"
      "Spam1111111111111111111111111111111111111111,EPjFWdd5AufqSSqeM2qN1xzybapC8G4wEGGkZwyTDt1v",
      path);  // watchlist first; JUP (held and watched) only once
  pricePath(p, path, 60);  // too small for a second mint: SOL only
  TEST_ASSERT_EQUAL_STRING("/price/v3?ids=So11111111111111111111111111111111111111112", path);
}

void test_watchlist_is_priced_without_holding_it() {
  Portfolio p;
  build(true, &p);  // holds SOL, USDC, JUP; no BTC
  TEST_ASSERT_EQUAL_STRING("BTC", p.watch[0].symbol);
  TEST_ASSERT_FALSE(p.watch[0].priced);  // not in kTokenPrices
  TEST_ASSERT_EQUAL_STRING("ETH", p.watch[1].symbol);
  TEST_ASSERT_EQUAL_STRING("SOL", p.watch[2].symbol);
  TEST_ASSERT_DOUBLE_WITHIN(1e-4, 142.31, p.watch[2].usdPrice);
  TEST_ASSERT_EQUAL_STRING("JUP", p.watch[3].symbol);
  TEST_ASSERT_FLOAT_WITHIN(1e-4, -0.9f, p.watch[3].change24h);
  TEST_ASSERT_EQUAL_STRING("WIF", p.watch[5].symbol);
  // Watching doesn't count as owning: the total is still only the holdings.
  TEST_ASSERT_DOUBLE_WITHIN(0.01, 6.12 * 142.31 + 250 + 138.6, p.totalUsd);
}

void test_failed_prices_keep_the_last_known_ones() {
  Portfolio old;
  build(true, &old);  // a good refresh: SOL, USDC, JUP priced
  Portfolio p;
  JsonDocument doc;
  deserializeJson(doc, kBalance);
  portfolioStart(doc["result"], &p);
  JsonDocument filter;
  tokenAccountsFilter(filter);
  deserializeJson(doc, kTokens, DeserializationOption::Filter(filter));
  portfolioAddTokens(doc["result"], &p);
  // ...then the price request fails:
  portfolioCarryPrices(old, &p);
  portfolioFinish(&p, true);
  TEST_ASSERT_EQUAL(3, p.count);  // still SOL, USDC, JUP (priced from last time)
  TEST_ASSERT_DOUBLE_WITHIN(0.01, 6.12 * 142.31 + 250 + 138.6, p.totalUsd);
  TEST_ASSERT_TRUE(p.watch[2].priced);  // watchlist SOL too
  TEST_ASSERT_FALSE(p.watch[0].priced);  // BTC was never priced: still unknown
}

void test_devnet_usdc_is_one_dollar() {
  Portfolio p;
  JsonDocument doc;
  deserializeJson(doc, R"({"value":0})");
  portfolioStart(doc.as<JsonVariantConst>(), &p);
  deserializeJson(doc, R"({"value":[{"account":{"data":{"parsed":{"info":{
    "mint":"4zMMC9srt5Ri5X14GAgXhaHii3GnPAEERYPJgZJDncDU",
    "tokenAmount":{"amount":"25000000","decimals":6}}}}}}]})");
  portfolioAddTokens(doc.as<JsonVariantConst>(), &p);
  portfolioFinish(&p, false);  // no price answer at all: USDC still counts
  TEST_ASSERT_EQUAL_STRING("USDC", p.items[0].symbol);
  TEST_ASSERT_TRUE(p.anyPriced);
  TEST_ASSERT_DOUBLE_WITHIN(1e-9, 25.0, p.totalUsd);
  char path[256];
  pricePath(p, path, sizeof path);  // and isn't asked about
  TEST_ASSERT_NULL(strstr(path, "4zMMC"));
}

void test_find_one_token() {
  static Portfolio p;
  build(true, &p);
  const Holding* jup = portfolioFindHeld(p, "JUPyiwrYJFskUPiHa7hkeR8VUtAeFoSYbKedZNsDvCN");
  TEST_ASSERT_NOT_NULL(jup);
  TEST_ASSERT_EQUAL_STRING("JUP", jup->symbol);
  // SOL is found by "" (how holdings store it) and by wrapped SOL's mint (the watchlist's).
  const Holding* sol = portfolioFindHeld(p, "So11111111111111111111111111111111111111112");
  TEST_ASSERT_NOT_NULL(sol);
  TEST_ASSERT_EQUAL_STRING("SOL", sol->symbol);
  TEST_ASSERT_EQUAL_PTR(sol, portfolioFindHeld(p, ""));
  const Holding* watchSol = portfolioFindWatch(p, "");
  TEST_ASSERT_NOT_NULL(watchSol);
  TEST_ASSERT_EQUAL_STRING("SOL", watchSol->symbol);
  // Watched but not held: BTC.
  TEST_ASSERT_NULL(portfolioFindHeld(p, "cbbtcf3aa214zXHbiAZQwf4122FBYbraNdFqgw4iMij"));
  TEST_ASSERT_NOT_NULL(portfolioFindWatch(p, "cbbtcf3aa214zXHbiAZQwf4122FBYbraNdFqgw4iMij"));
}

// The Signer's "≈ $": a held token's price, a watched coin's price, nothing for a stranger.
void test_price_of() {
  static Portfolio p;
  build(true, &p);
  const Holding* jup = portfolioFindHeld(p, "JUPyiwrYJFskUPiHa7hkeR8VUtAeFoSYbKedZNsDvCN");
  TEST_ASSERT_DOUBLE_WITHIN(1e-9, jup->usdPrice,
                            portfolioPriceOf(p, "JUPyiwrYJFskUPiHa7hkeR8VUtAeFoSYbKedZNsDvCN"));
  TEST_ASSERT_TRUE(portfolioPriceOf(p, kWrappedSolMint) > 0);  // SOL by wrapped SOL's mint
  TEST_ASSERT_EQUAL_DOUBLE(0, portfolioPriceOf(p, "Unknown1111111111111111111111111111111111"));
}

void test_watchlist_from_setup() {
  char csv[80];
  portfolioWatchlist(csv, sizeof csv);
  TEST_ASSERT_EQUAL_STRING("BTC,ETH,SOL,JUP,BONK,WIF", csv);  // the default
  // Your order; a typo and a repeat are skipped, and the grid is filled up to 6.
  portfolioSetWatchlist("SOL,JUP,Nope,SOL,USDC");
  portfolioWatchlist(csv, sizeof csv);
  TEST_ASSERT_EQUAL_STRING("SOL,JUP,USDC,BTC,ETH,BONK", csv);
  static Portfolio p;
  portfolioInitWatch(&p);
  TEST_ASSERT_EQUAL_STRING("SOL", p.watch[0].symbol);
  TEST_ASSERT_EQUAL_STRING("EPjFWdd5AufqSSqeM2qN1xzybapC8G4wEGGkZwyTDt1v", p.watch[2].mint);
  portfolioSetWatchlist("");  // back to the default for the other tests
  portfolioWatchlist(csv, sizeof csv);
  TEST_ASSERT_EQUAL_STRING("BTC,ETH,SOL,JUP,BONK,WIF", csv);
}

void test_hide_small_balances() {
  static Portfolio p;
  build(true, &p);  // SOL $870.94, USDC $250, JUP $138.60
  JsonDocument doc;
  deserializeJson(doc, kBalance);
  portfolioStart(doc["result"], &p);
  JsonDocument filter;
  tokenAccountsFilter(filter);
  deserializeJson(doc, kTokens, DeserializationOption::Filter(filter));
  portfolioAddTokens(doc["result"], &p);
  deserializeJson(doc, kTokenPrices);
  portfolioApplyPrices(doc.as<JsonVariantConst>(), &p);
  portfolioFinish(&p, true, 200.0);  // hide under $200: JUP goes
  TEST_ASSERT_EQUAL(2, p.count);
  TEST_ASSERT_EQUAL_STRING("SOL", p.items[0].symbol);
  TEST_ASSERT_EQUAL_STRING("USDC", p.items[1].symbol);
  TEST_ASSERT_EQUAL(2, p.hidden);  // JUP + the unpriced spam token
  TEST_ASSERT_DOUBLE_WITHIN(0.01, 6.12 * 142.31 + 250, p.totalUsd);
}

void test_euros() {
  static Portfolio p;
  build(true, &p);
  moneySetEuro(true);
  char path[600];
  pricePath(p, path, sizeof path);
  TEST_ASSERT_NOT_NULL(strstr(path, ",HzwqbKZw8HxMN6bF2yFZNrht3c2iXXzpKcFu7uBEDKtr"));  // EURC
  char s[24];
  formatMoney(1250, s, sizeof s);  // no rate yet: still dollars
  TEST_ASSERT_EQUAL_STRING("$1,250.00", s);
  JsonDocument doc;
  deserializeJson(doc, R"({"HzwqbKZw8HxMN6bF2yFZNrht3c2iXXzpKcFu7uBEDKtr":{"usdPrice":1.25}})");
  portfolioApplyPrices(doc.as<JsonVariantConst>(), &p);
  TEST_ASSERT_DOUBLE_WITHIN(1e-9, 1.25, p.usdPerEur);
  moneySetEurRate(p.usdPerEur);
  formatMoney(1250, s, sizeof s);  // $1,250 at $1.25 per euro = 1,000 euros
  TEST_ASSERT_EQUAL_STRING("\xE2\x82\xAC" "1,000.00", s);
  moneySetEuro(false);
  formatMoney(1250, s, sizeof s);
  TEST_ASSERT_EQUAL_STRING("$1,250.00", s);
}

void test_format_usd() {
  char s[24];
  formatMoney(1284.5, s, sizeof s);
  TEST_ASSERT_EQUAL_STRING("$1,284.50", s);
  formatMoney(12840.4, s, sizeof s);
  TEST_ASSERT_EQUAL_STRING("$12,840", s);
  formatMoney(1234567.0, s, sizeof s);
  TEST_ASSERT_EQUAL_STRING("$1,234,567", s);
  formatMoney(0.42, s, sizeof s);
  TEST_ASSERT_EQUAL_STRING("$0.42", s);
  formatMoney(0.0000192271, s, sizeof s);
  TEST_ASSERT_EQUAL_STRING("$0.000019", s);
  formatMoney(0, s, sizeof s);
  TEST_ASSERT_EQUAL_STRING("$0.00", s);
}

void test_format_amount() {
  char s[24];
  formatAmount(6.12, s, sizeof s);
  TEST_ASSERT_EQUAL_STRING("6.12", s);
  formatAmount(6.1, s, sizeof s);
  TEST_ASSERT_EQUAL_STRING("6.1", s);
  formatAmount(210, s, sizeof s);
  TEST_ASSERT_EQUAL_STRING("210", s);
  formatAmount(1200000, s, sizeof s);
  TEST_ASSERT_EQUAL_STRING("1.2M", s);
  formatAmount(1000000, s, sizeof s);
  TEST_ASSERT_EQUAL_STRING("1M", s);
  formatAmount(0.0042, s, sizeof s);
  TEST_ASSERT_EQUAL_STRING("0.0042", s);
  formatAmount(250, s, sizeof s);
  TEST_ASSERT_EQUAL_STRING("250", s);
}

void test_format_change() {
  char s[40];
  bool up = false;
  formatChange(1284.50, 1252.40, s, sizeof s, &up);
  TEST_ASSERT_TRUE(up);
  TEST_ASSERT_EQUAL_STRING("\xE2\x96\xB2 $32.10 (2.6%)", s);
  formatChange(100, 110, s, sizeof s, &up);
  TEST_ASSERT_FALSE(up);
  TEST_ASSERT_EQUAL_STRING("\xE2\x96\xBC $10.00 (9.1%)", s);
}

void test_format_percent() {
  char s[16];
  bool up = false;
  formatPercent(1.84f, s, sizeof s, &up);
  TEST_ASSERT_TRUE(up);
  TEST_ASSERT_EQUAL_STRING("\xE2\x96\xB2 1.8%", s);
  formatPercent(-0.9f, s, sizeof s, &up);
  TEST_ASSERT_FALSE(up);
  TEST_ASSERT_EQUAL_STRING("\xE2\x96\xBC 0.9%", s);
  formatPercent(0.01f, s, sizeof s, &up);
  TEST_ASSERT_EQUAL_STRING("0.0%", s);
}

void setUp() {}
void tearDown() {}

static void test_jupiter_token_names() {
  // Trimmed from a Tokens API v2 answer: verified, not verified, a fake "USDC", odd letters.
  const char* answer = R"([
    {"id":"WENWENvqqNya429ubCdR81ZmD69brwQaaBYY6p3LCpk","symbol":"WEN","decimals":5,"isVerified":true,"usdPrice":0.00002,"stats24h":{"x":1}},
    {"id":"ScamScamScamScamScamScamScamScamScamScamScam","symbol":"FREE","decimals":6,"isVerified":false},
    {"id":"FakeUsdcFakeUsdcFakeUsdcFakeUsdcFakeUsdcFake","symbol":"USDC","decimals":6,"isVerified":true},
    {"id":"OddOddOddOddOddOddOddOddOddOddOddOddOddOddOd","symbol":"W\u0415N","decimals":6,"isVerified":true},
    {"id":"EPjFWdd5AufqSSqeM2qN1xzybapC8G4wEGGkZwyTDt1v","symbol":"USDC","decimals":6,"isVerified":true}
  ])";
  JsonDocument filter, doc;
  jupiterTokensFilter(filter);
  TEST_ASSERT_FALSE(deserializeJson(doc, answer, DeserializationOption::Filter(filter)));
  ListedToken list[kMaxListed];
  int n = jupiterTokensAdd(doc.as<JsonVariantConst>(), list, 0, kMaxListed);
  TEST_ASSERT_EQUAL(1, n);
  TEST_ASSERT_EQUAL_STRING("WEN", list[0].symbol);
  TEST_ASSERT_EQUAL(5, list[0].decimals);
}

static void test_unnamed_mints_for_the_search() {
  Portfolio p = {};
  p.count = 3;
  strcpy(p.items[0].mint, "");  // SOL itself
  strcpy(p.items[1].mint, "EPjFWdd5AufqSSqeM2qN1xzybapC8G4wEGGkZwyTDt1v");  // USDC: ours
  strcpy(p.items[2].mint, "WENWENvqqNya429ubCdR81ZmD69brwQaaBYY6p3LCpk");
  char out[200];
  portfolioUnnamedMints(p, out, sizeof out);
  TEST_ASSERT_EQUAL_STRING("WENWENvqqNya429ubCdR81ZmD69brwQaaBYY6p3LCpk", out);
}

static void test_your_own_tokens() {
  char out[8 * 45];
  cleanMintList(" WENWENvqqNya429ubCdR81ZmD69brwQaaBYY6p3LCpk\r\nshort, "
                "ScamScamScamScamScamScamScamScamScamScamScam ", out, sizeof out);
  TEST_ASSERT_EQUAL_STRING(
      "WENWENvqqNya429ubCdR81ZmD69brwQaaBYY6p3LCpk,ScamScamScamScamScamScamScamScamScamScamScam", out);
  // A token you added is taken even when Jupiter hasn't verified it.
  const char* answer = R"([{"id":"ScamScamScamScamScamScamScamScamScamScamScam","symbol":"MINE","decimals":6,"isVerified":false},
                           {"id":"OtherOtherOtherOtherOtherOtherOtherOtherOthe","symbol":"NOPE","decimals":6,"isVerified":false}])";
  JsonDocument filter, doc;
  jupiterTokensFilter(filter);
  TEST_ASSERT_FALSE(deserializeJson(doc, answer, DeserializationOption::Filter(filter)));
  ListedToken list[kMaxListed];
  int n = jupiterTokensAdd(doc.as<JsonVariantConst>(), list, 0, kMaxListed, out);
  TEST_ASSERT_EQUAL(1, n);
  TEST_ASSERT_EQUAL_STRING("MINE", list[0].symbol);
}

// The X handle from the setup page: whatever people paste, Sigly keeps just the handle.
void test_x_handle() {
  char h[16];
  const char* same[] = {"A7exSOL", "@A7exSOL", " @A7exSOL ", "https://x.com/A7exSOL",
                        "x.com/A7exSOL?s=21", "https://twitter.com/A7exSOL"};
  for (const char* typed : same) {
    cleanXHandle(typed, h, sizeof h);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("A7exSOL", h, typed);
  }
  cleanXHandle("", h, sizeof h);
  TEST_ASSERT_EQUAL_STRING("", h);
  cleanXHandle("not a@handle", h, sizeof h);  // a space inside: stops at "not"
  TEST_ASSERT_EQUAL_STRING("not", h);
  cleanXHandle("<script>", h, sizeof h);  // nothing X allows
  TEST_ASSERT_EQUAL_STRING("", h);
  cleanXHandle("A7ex!", h, sizeof h);
  TEST_ASSERT_EQUAL_STRING("", h);
  cleanXHandle("abcdefghijklmnop", h, sizeof h);  // 16 characters: longer than X allows
  TEST_ASSERT_EQUAL_STRING("", h);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_mainnet_hides_unpriced_and_sorts_by_value);
  RUN_TEST(test_devnet_keeps_unpriced_tokens_after_sol);
  RUN_TEST(test_same_mint_in_two_accounts_adds_up);
  RUN_TEST(test_rejects_an_error_answer);
  RUN_TEST(test_price_path);
  RUN_TEST(test_watchlist_is_priced_without_holding_it);
  RUN_TEST(test_failed_prices_keep_the_last_known_ones);
  RUN_TEST(test_devnet_usdc_is_one_dollar);
  RUN_TEST(test_find_one_token);
  RUN_TEST(test_watchlist_from_setup);
  RUN_TEST(test_hide_small_balances);
  RUN_TEST(test_euros);
  RUN_TEST(test_price_of);
  RUN_TEST(test_format_usd);
  RUN_TEST(test_format_amount);
  RUN_TEST(test_format_change);
  RUN_TEST(test_format_percent);
  RUN_TEST(test_jupiter_token_names);
  RUN_TEST(test_unnamed_mints_for_the_search);
  RUN_TEST(test_your_own_tokens);
  RUN_TEST(test_x_handle);
  return UNITY_END();
}
