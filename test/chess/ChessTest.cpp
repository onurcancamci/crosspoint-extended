#include <gtest/gtest.h>

#include <cstring>

#include "ChessCore.h"
#include "ChessEngine.h"

namespace {

chess::SearchBuffers searchBuffers;

bool play(chess::Position& position, const char* algebraic) {
  chess::MoveList list;
  chess::generateLegalMoves(position, list);
  char buffer[6];
  for (int i = 0; i < list.count; ++i) {
    chess::moveToString(list.moves[i], buffer);
    if (std::strcmp(buffer, algebraic) == 0) {
      chess::Undo undo;
      chess::makeMove(position, list.moves[i], undo);
      return true;
    }
  }
  return false;
}

struct ObserverState {
  uint32_t calls = 0;
  uint32_t stopAfter = 0;
};

bool continueSearchPoll(void* raw) {
  auto* state = static_cast<ObserverState*>(raw);
  ++state->calls;
  return false;
}

bool stopEarlyPoll(void* raw) {
  auto* state = static_cast<ObserverState*>(raw);
  ++state->calls;
  return state->stopAfter != 0 && state->calls >= state->stopAfter;
}

void checkHashAtNode(chess::Position& position, const int depth) {
  ASSERT_EQ(position.hash, chess::computePositionHash(position));
  if (depth == 0) return;
  chess::MoveList list;
  chess::generateLegalMoves(position, list);
  for (int i = 0; i < list.count; ++i) {
    chess::Undo undo;
    chess::makeMove(position, list.moves[i], undo);
    checkHashAtNode(position, depth - 1);
    chess::unmakeMove(position, list.moves[i], undo);
  }
}

TEST(ChessCore, PerftStandardPositions) {
  const struct Case {
    const char* fen;
    int depth;
    uint64_t expected;
  } cases[] = {
      {"rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 4, 197281},
      {"r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq -", 3, 97862},
      {"8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - -", 4, 43238},
      {"r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq -", 3, 9467},
      {"rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ -", 3, 62379},
      {"r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10", 3, 89890},
  };
  for (const Case& testCase : cases) {
    chess::Position position;
    ASSERT_TRUE(chess::parseFen(testCase.fen, position));
    EXPECT_EQ(chess::perft(position, testCase.depth), testCase.expected) << testCase.fen;
    EXPECT_EQ(position.hash, chess::computePositionHash(position));
  }
}

TEST(ChessCore, IncrementalHashMatchesFullScan) {
  const char* fens[] = {
      "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
      "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq -",
      "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq -",
      "rnbqkbnr/ppp1pppp/8/3pP3/8/8/PPPP1PPP/RNBQKBNR w KQkq d6 0 3",
  };
  for (const char* fen : fens) {
    chess::Position position;
    ASSERT_TRUE(chess::parseFen(fen, position));
    checkHashAtNode(position, 2);
  }
}

TEST(ChessCore, FenRoundTripAndSan) {
  const char* fen = "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1";
  chess::Position position;
  ASSERT_TRUE(chess::parseFen(fen, position));
  char out[90];
  chess::positionToFen(position, out);
  EXPECT_STREQ(out, fen);

  chess::Position start;
  chess::setStartPosition(start);
  EXPECT_TRUE(play(start, "e2e4"));
  EXPECT_TRUE(play(start, "e7e5"));
  EXPECT_TRUE(play(start, "g1f3"));
  EXPECT_TRUE(play(start, "b8c6"));
  chess::MoveList list;
  chess::generateLegalMoves(start, list);
  bool found = false;
  for (int i = 0; i < list.count; ++i) {
    if (chess::pieceType(start.squares[list.moves[i].from]) != chess::Knight) continue;
    char lan[6];
    chess::moveToString(list.moves[i], lan);
    if (std::strcmp(lan, "f3g5") != 0) continue;
    char san[10];
    chess::moveToSan(start, list.moves[i], san);
    EXPECT_STREQ(san, "Ng5");
    found = true;
  }
  EXPECT_TRUE(found);
}

TEST(ChessCore, RepetitionWindow) {
  const uint64_t a = 111;
  const uint64_t b = 222;
  const uint64_t keys[] = {a, b, a, b, a};
  EXPECT_EQ(chess::repetitionCount(keys, 5, 4), 3);
  EXPECT_EQ(chess::repetitionCount(keys, 5, 2), 2);
  EXPECT_EQ(chess::repetitionCount(keys, 5, 1), 1);
  EXPECT_EQ(chess::repetitionCount(keys, 5, 0), 1);
  EXPECT_EQ(chess::repetitionCount(keys, 5, 400), 3);
}

TEST(ChessEngine, EvaluationIsSymmetric) {
  chess::Position position;
  ASSERT_TRUE(chess::parseFen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", position));
  EXPECT_EQ(chess::evaluate(position), 0);
  ASSERT_TRUE(chess::parseFen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR b KQkq - 0 1", position));
  EXPECT_EQ(chess::evaluate(position), 0);
  ASSERT_TRUE(chess::parseFen("4k3/8/8/8/8/8/8/3QK3 w - -", position));
  EXPECT_GT(chess::evaluate(position), 500);
  ASSERT_TRUE(chess::parseFen("4k3/8/8/8/8/8/8/3QK3 b - -", position));
  EXPECT_LT(chess::evaluate(position), -500);
}

TEST(ChessEngine, FindsBackRankMate) {
  chess::Position position;
  ASSERT_TRUE(chess::parseFen("6k1/5ppp/8/8/8/8/8/4R2K w - -", position));
  const chess::SearchResult result = chess::search(position, 3, searchBuffers);
  ASSERT_TRUE(result.hasMove);
  char move[6];
  chess::moveToString(result.best, move);
  EXPECT_STREQ(move, "e1e8");
  EXPECT_GE(result.score, chess::kMateThreshold);
}

TEST(ChessEngine, TakesFreeMaterial) {
  chess::Position position;
  ASSERT_TRUE(chess::parseFen("7k/8/8/8/7q/8/8/K6R w - -", position));
  const chess::SearchResult result = chess::search(position, 3, searchBuffers);
  ASSERT_TRUE(result.hasMove);
  char move[6];
  chess::moveToString(result.best, move);
  EXPECT_STREQ(move, "h1h4");
}

TEST(ChessEngine, ReportsNoMoveInMateAndStalemate) {
  chess::Position position;
  ASSERT_TRUE(chess::parseFen("rnb1kbnr/pppp1ppp/8/4p3/6Pq/5P2/PPPPP2P/RNBQKBNR w KQkq -", position));
  EXPECT_FALSE(chess::search(position, 3, searchBuffers).hasMove);
  ASSERT_TRUE(chess::parseFen("7k/5Q2/6K1/8/8/8/8/8 b - -", position));
  EXPECT_FALSE(chess::search(position, 3, searchBuffers).hasMove);
}

TEST(ChessEngine, LeavesPositionUntouchedAndPicksLegalMove) {
  const char* fen = "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq -";
  chess::Position position;
  ASSERT_TRUE(chess::parseFen(fen, position));
  const chess::Position before = position;
  const chess::SearchResult result = chess::search(position, 3, searchBuffers);
  ASSERT_TRUE(result.hasMove);
  EXPECT_EQ(std::memcmp(&position, &before, sizeof(chess::Position)), 0);

  chess::MoveList legal;
  chess::generateLegalMoves(position, legal);
  bool found = false;
  for (int i = 0; i < legal.count; ++i) {
    if (legal.moves[i].from == result.best.from && legal.moves[i].to == result.best.to &&
        legal.moves[i].promotion == result.best.promotion) {
      found = true;
    }
  }
  EXPECT_TRUE(found);
}

TEST(ChessEngine, NodeBudgetStopsSearchButReturnsLegalMove) {
  chess::Position position;
  ASSERT_TRUE(chess::parseFen("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq -", position));
  const chess::SearchResult limited = chess::search(position, 4, searchBuffers, 200);
  EXPECT_TRUE(limited.budgetExhausted);
  EXPECT_TRUE(limited.hasMove);
  EXPECT_LE(limited.nodes, 200);

  const chess::SearchResult full = chess::search(position, 4, searchBuffers, 0);
  EXPECT_FALSE(full.budgetExhausted);
  EXPECT_TRUE(full.hasMove);
  EXPECT_GT(full.nodes, limited.nodes);
}

TEST(ChessEngine, SearchIsDeterministicAcrossReusedBuffers) {
  chess::Position position;
  ASSERT_TRUE(chess::parseFen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", position));
  const chess::SearchResult first = chess::search(position, 3, searchBuffers, 20000);
  const chess::SearchResult second = chess::search(position, 3, searchBuffers, 20000);
  ASSERT_TRUE(first.hasMove);
  ASSERT_TRUE(second.hasMove);
  EXPECT_EQ(first.best.from, second.best.from);
  EXPECT_EQ(first.best.to, second.best.to);
  EXPECT_EQ(first.best.promotion, second.best.promotion);
  EXPECT_EQ(first.score, second.score);
  EXPECT_EQ(first.nodes, second.nodes);
}

TEST(ChessEngine, ObserverPollsWithoutChangingResult) {
  const char* fen = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";
  chess::Position plainPosition;
  chess::Position observedPosition;
  ASSERT_TRUE(chess::parseFen(fen, plainPosition));
  ASSERT_TRUE(chess::parseFen(fen, observedPosition));

  const chess::SearchResult plain = chess::search(plainPosition, 3, searchBuffers, 20000);
  ObserverState state;
  const chess::SearchObserver observer{&state, &continueSearchPoll};
  const chess::SearchResult observed = chess::search(observedPosition, 3, searchBuffers, 20000, &observer);

  EXPECT_GT(state.calls, 1u);
  EXPECT_FALSE(observed.budgetExhausted);
  EXPECT_EQ(observed.nodes, plain.nodes);
  EXPECT_EQ(observed.score, plain.score);
  EXPECT_EQ(observed.best.from, plain.best.from);
  EXPECT_EQ(observed.best.to, plain.best.to);
  EXPECT_EQ(observed.best.promotion, plain.best.promotion);
}

TEST(ChessEngine, ObserverCanStopSearchEarlyAndKeepsLegalMove) {
  const char* fen = "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq -";
  chess::Position position;
  ASSERT_TRUE(chess::parseFen(fen, position));
  const chess::Position before = position;
  ObserverState state;
  state.stopAfter = 3;
  const chess::SearchObserver observer{&state, &stopEarlyPoll};
  const chess::SearchResult result = chess::search(position, 4, searchBuffers, 0, &observer);

  EXPECT_GE(state.calls, 3u);
  EXPECT_TRUE(result.budgetExhausted);
  EXPECT_TRUE(result.hasMove);
  EXPECT_EQ(std::memcmp(&position, &before, sizeof(chess::Position)), 0);

  chess::MoveList legal;
  chess::generateLegalMoves(position, legal);
  bool found = false;
  for (int i = 0; i < legal.count; ++i) {
    if (legal.moves[i].from == result.best.from && legal.moves[i].to == result.best.to &&
        legal.moves[i].promotion == result.best.promotion) {
      found = true;
    }
  }
  EXPECT_TRUE(found);
}

}  // namespace
