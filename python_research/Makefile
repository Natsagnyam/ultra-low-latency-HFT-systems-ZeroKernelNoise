# Natska Quant Toolkit — Makefile
.PHONY: all install test clean run

all: install run

install:
	pip install -r requirements.txt

run:
	python signal_engine.py

test:
	python -m pytest tests/ -v

clean:
	rm -rf data/ results/ __pycache__ *.pyc

format:
	black *.py
	isort *.py

lint:
	flake8 *.py
	mypy *.py
