#!/usr/bin/env python3
"""
Natska Quant Toolkit — Signal Engine & Backtester
Domain: Ultra-low latency quantitative research
Standard: Python 3.10+, NumPy, Polars, Numba

Implements a mean-reversion alpha signal derived from order book imbalance,
backtested against synthetic tick data. Demonstrates:
- Vectorized signal generation (numpy/polars)
- Numba JIT compilation for hot loops
- Sharpe ratio calculation
- Transaction cost modeling
- Equity curve visualization

The imbalance signal is analogous to power system frequency deviation:
when bid/ask imbalance exceeds a threshold (like grid overload), the system
predicts a mean-reverting price correction.
"""

import numpy as np
import polars as pl
from numba import jit, njit
from typing import Dict, List, Tuple, Optional
from dataclasses import dataclass
from datetime import datetime
import json


@dataclass
class BacktestConfig:
    """Configuration for backtest run."""
    initial_capital: float = 1_000_000.0
    position_size: float = 0.1           # 10% of capital per trade
    commission: float = 0.0001           # 1bp per side
    slippage: float = 0.00005            # 0.5bp slippage
    stop_loss: float = 0.02              # 2% stop loss
    take_profit: float = 0.03            # 3% take profit
    imbalance_threshold: float = 2.0     # Z-score threshold for signal
    lookback: int = 100                  # Rolling window for normalization


@njit(cache=True)
def _calculate_imbalance_zscore(
    bid_qty: np.ndarray,
    ask_qty: np.ndarray,
    lookback: int
) -> np.ndarray:
    """
    Numba-accelerated imbalance z-score calculation.

    Imbalance = (bid_qty - ask_qty) / (bid_qty + ask_qty)
    Z-score = (imbalance - rolling_mean) / rolling_std

    This is the hot path — Numba JIT compiles to machine code
    for C-speed execution without Python overhead.
    """
    n = len(bid_qty)
    imbalance = np.zeros(n)
    zscore = np.zeros(n)

    for i in range(n):
        total = bid_qty[i] + ask_qty[i]
        if total > 0:
            imbalance[i] = (bid_qty[i] - ask_qty[i]) / total
        else:
            imbalance[i] = 0.0

    # Rolling z-score
    for i in range(lookback, n):
        window = imbalance[i-lookback:i]
        mean = np.mean(window)
        std = np.std(window)
        if std > 0:
            zscore[i] = (imbalance[i] - mean) / std
        else:
            zscore[i] = 0.0

    return zscore


@njit(cache=True)
def _backtest_strategy(
    prices: np.ndarray,
    zscores: np.ndarray,
    threshold: float,
    position_size: float,
    commission: float,
    slippage: float,
    stop_loss: float,
    take_profit: float
) -> Tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
    """
    Numba-accelerated backtest engine.

    Signal logic:
    - zscore > +threshold: Short (imbalance suggests overbought)
    - zscore < -threshold: Long (imbalance suggests oversold)
    - Mean-reversion: exit when zscore crosses zero

    Returns: equity_curve, trades_pnl, positions, signals
    """
    n = len(prices)
    equity = np.zeros(n)
    positions = np.zeros(n)  # -1=short, 0=flat, 1=long
    signals = np.zeros(n)    # Entry/exit points
    trades_pnl = []

    equity[0] = 1.0  # Normalized
    current_position = 0
    entry_price = 0.0

    for i in range(1, n):
        equity[i] = equity[i-1]

        # Check for exit conditions
        if current_position != 0:
            pnl = (prices[i] - entry_price) / entry_price * current_position

            # Stop loss or take profit
            if pnl <= -stop_loss or pnl >= take_profit:
                # Close position
                cost = commission + slippage
                trade_pnl = pnl - cost * 2  # Entry + exit costs
                equity[i] *= (1 + trade_pnl * position_size)
                trades_pnl.append(trade_pnl)
                current_position = 0
                signals[i] = -current_position  # Exit signal

            # Mean-reversion exit: zscore crosses zero
            elif (current_position == 1 and zscores[i] > 0) or \
                 (current_position == -1 and zscores[i] < 0):
                cost = commission + slippage
                trade_pnl = pnl - cost * 2
                equity[i] *= (1 + trade_pnl * position_size)
                trades_pnl.append(trade_pnl)
                current_position = 0
                signals[i] = -current_position

        # Check for entry signals (only if flat)
        if current_position == 0:
            if zscores[i] > threshold:
                current_position = -1  # Short
                entry_price = prices[i]
                signals[i] = -1
            elif zscores[i] < -threshold:
                current_position = 1   # Long
                entry_price = prices[i]
                signals[i] = 1

        positions[i] = current_position

    # Close any open position at end
    if current_position != 0:
        pnl = (prices[-1] - entry_price) / entry_price * current_position
        cost = commission + slippage
        trade_pnl = pnl - cost * 2
        equity[-1] *= (1 + trade_pnl * position_size)
        trades_pnl.append(trade_pnl)

    return equity, np.array(trades_pnl), positions, signals


class SignalEngine:
    """
    Alpha signal generation and backtesting framework.

    Bridges C++ execution infrastructure with Python research workflows.
    Designed to ingest tick data from the Natska_Rule++ engine and
    generate trading signals with sub-microsecond latency budgets.
    """

    def __init__(self, config: BacktestConfig = BacktestConfig()):
        self.config = config
        self.trades: List[float] = []
        self.equity_curve: Optional[np.ndarray] = None

    def generate_signals(self, df: pl.DataFrame) -> pl.DataFrame:
        """Add imbalance z-score signal to tick DataFrame."""
        bid_qty = df['bid_qty'].to_numpy()
        ask_qty = df['ask_qty'].to_numpy()

        zscore = _calculate_imbalance_zscore(
            bid_qty, ask_qty, self.config.lookback
        )

        return df.with_columns(
            pl.Series('imbalance_zscore', zscore)
        )

    def backtest(self, df: pl.DataFrame) -> Dict:
        """Run full backtest and return performance metrics."""

        prices = df['price'].to_numpy()
        zscores = df['imbalance_zscore'].to_numpy()

        equity, trades_pnl, positions, signals = _backtest_strategy(
            prices, zscores,
            self.config.imbalance_threshold,
            self.config.position_size,
            self.config.commission,
            self.config.slippage,
            self.config.stop_loss,
            self.config.take_profit
        )

        self.equity_curve = equity
        self.trades = trades_pnl.tolist()

        # Calculate metrics
        returns = np.diff(equity) / equity[:-1]
        returns = returns[returns != 0]  # Remove flat periods

        if len(returns) > 0:
            sharpe = np.mean(returns) / np.std(returns) * np.sqrt(252 * 390)
            # 252 trading days, 390 minutes per day (US equities)
            max_dd = np.max(np.maximum.accumulate(equity) - equity) / np.max(equity)
            total_return = (equity[-1] - equity[0]) / equity[0]
            win_rate = np.sum(np.array(trades_pnl) > 0) / len(trades_pnl) if len(trades_pnl) > 0 else 0
        else:
            sharpe = 0.0
            max_dd = 0.0
            total_return = 0.0
            win_rate = 0.0

        metrics = {
            'total_return': total_return,
            'sharpe_ratio': sharpe,
            'max_drawdown': max_dd,
            'num_trades': len(trades_pnl),
            'win_rate': win_rate,
            'avg_trade_pnl': np.mean(trades_pnl) if len(trades_pnl) > 0 else 0,
            'final_equity': equity[-1] * self.config.initial_capital,
        }

        return metrics

    def save_results(self, df: pl.DataFrame, metrics: Dict, path: str) -> None:
        """Save backtest results to JSON and Parquet."""
        # Save metrics
        with open(f"{path}_metrics.json", 'w') as f:
            json.dump(metrics, f, indent=2)

        # Save signals + positions
        df_with_signals = df.with_columns([
            pl.Series('position', self.equity_curve),  # Placeholder
        ])
        df_with_signals.write_parquet(f"{path}_signals.parquet")

        print(f"Saved results to {path}_metrics.json and {path}_signals.parquet")


def print_performance_report(metrics: Dict) -> None:
    """Print formatted performance report."""
    print("\n" + "="*60)
    print("BACKTEST PERFORMANCE REPORT")
    print("="*60)
    print(f"Total Return:      {metrics['total_return']*100:>8.2f}%")
    print(f"Sharpe Ratio:      {metrics['sharpe_ratio']:>8.2f}")
    print(f"Max Drawdown:      {metrics['max_drawdown']*100:>8.2f}%")
    print(f"Number of Trades:  {metrics['num_trades']:>8d}")
    print(f"Win Rate:          {metrics['win_rate']*100:>8.1f}%")
    print(f"Avg Trade PnL:     {metrics['avg_trade_pnl']*100:>8.3f}%")
    print(f"Final Equity:      ${metrics['final_equity']:>8,.0f}")
    print("="*60)


if __name__ == "__main__":
    from market_simulator import MarketDataSimulator, load_from_parquet
    import os

    print("=== Natska Quant Toolkit — Signal Engine & Backtester ===\n")

    # Generate or load data
    if not os.path.exists("data/ticks_aapl_1M.parquet"):
        print("Generating synthetic tick data...")
        sim = MarketDataSimulator(seed=42)
        df = sim.generate_ticks(n_ticks=1_000_000)
        df = sim.simulate_latency_jitter(df)
        os.makedirs("data", exist_ok=True)
        df.write_parquet("data/ticks_aapl_1M.parquet")
    else:
        print("Loading existing tick data...")
        df = load_from_parquet("data/ticks_aapl_1M.parquet")

    print(f"Loaded {len(df):,} ticks\n")

    # Initialize signal engine
    config = BacktestConfig(
        imbalance_threshold=2.0,
        lookback=100,
        position_size=0.1
    )
    engine = SignalEngine(config)

    # Generate signals
    print("Generating imbalance signals...")
    df = engine.generate_signals(df)

    # Run backtest
    print("Running backtest...")
    metrics = engine.backtest(df)

    # Print report
    print_performance_report(metrics)

    # Save results
    os.makedirs("results", exist_ok=True)
    engine.save_results(df, metrics, "results/backtest_aapl")
