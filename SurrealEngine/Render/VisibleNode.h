#pragma once

class VisibleFrame;
class BspNode;

class VisibleNode
{
public:
	void Draw(VisibleFrame* frame);

	BspNode* Node = nullptr;
	bool Front = false;
	uint32_t PolyFlags = 0;
#ifdef SURREAL_BADGE
	int FirstSpan = -1, NumSpans = 0; // The visible pixels: in VisibleFrame::Spans, for a portal in VisiblePortal::Spans
#endif
};
